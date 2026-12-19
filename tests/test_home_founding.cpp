#include "home_town_supply.h"
#include "alpha_content_ids.h"
#include "base_migration_domain.h"
#include "base_morale_domain.h"
#include "base_population_domain.h"
#include "collision.h"
#include "game_flow.h"
#include "home_founding_domain.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"
#include "test_temp_directory.h"
#include "economy_domain.h"
#include "raid_lifecycle.h"
#include "raid_optics_legacy_fixture.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <queue>

namespace {
const auto &content = publishedContentRegistry();
auto fresh() { return makeNewHomeProfile("founding-tests", content); }
auto assets(const ProfileState &profile) {
  return nlohmann::json::parse(
             serializeProfileEnvelope(profile, content.contentVersion()))
      .at("payload")
      .at("assets");
}
auto found(ProfileState &profile, std::size_t index = 0,
           std::string tx = "found") {
  const auto &plot = homePlotDefinitions()[index];
  return executeHomeFounding(profile, content, plot.id, kFoundingRegion,
                             plot.corePosition,
                             {profile.revision, std::move(tx)});
}
} // namespace

TEST(HomeFoundingTest, SurveyIsRealUnestablishedStateWithFiniteAssets) {
  const auto profile = fresh();
  EXPECT_TRUE(validateProfileState(profile, content).valid);
  EXPECT_FALSE(profile.homeFounding.established);
  EXPECT_EQ(profile.basePopulation.ordinaryResidents, 0U);
  EXPECT_TRUE(profile.baseConstruction.facilities.empty());
  EXPECT_FALSE(
      profile.regionalOperations.technologyCore.baseSiteDefinitionId.valid());
  EXPECT_EQ(assets(profile),
            assets(makeNewAlphaProfile("founding-tests", content)));
  auto restored = deserializeProfileEnvelope(
      serializeProfileEnvelope(profile, content.contentVersion()), content);
  ASSERT_TRUE(restored.profile) << restored.message;
  EXPECT_EQ(profileStateFingerprint(profile),
            profileStateFingerprint(*restored.profile));
}

TEST(HomeFoundingTest, FixedTownFoodTransferAndClearanceSurviveReloadWithoutAWeapon) {
  const auto &plots=homePlotDefinitions(kFixedHomeTownLayout);
  for (const auto &plot:plots) {
    auto profile=makeNewHomeProfile("town-delivery",content,kFixedHomeTownLayout);
    ASSERT_TRUE(executeHomeFounding(profile,content,plot.id,kFoundingRegion,plot.corePosition,
      {profile.revision,"choose"}).succeeded);
    profile.homeFounding.town.roomId="food";
    profile.homeFounding.town.hasPlayerPosition=true;
    profile.homeFounding.town.playerPosition=townSupplyPoint(0);
    for (const auto action:{"open","identify","take"}) {
      const auto result=operateHomeTownSupply(profile,content,0,action,townSupplyPoint(0));
      ASSERT_TRUE(result.succeeded)<<result.message;
    }
    profile.homeFounding.town.roomId.clear();
    profile.homeFounding.town.playerPosition=plot.corePosition;
    ASSERT_TRUE(homeTownDeliverFood(profile,content).succeeded);
    ASSERT_FALSE(homeTownDeliverFood(profile,content).succeeded);
    EXPECT_FALSE(homeTownExpeditionReady(profile));
    const auto beforeAttempt=profileStateFingerprint(profile);
    // This is the independent relief rule. Trading permissions belong to the facility.
    EXPECT_FALSE(isReliefEligible(profile,content));
    EXPECT_EQ(beforeAttempt,profileStateFingerprint(profile));
    auto &town=profile.homeFounding.town;
    town.deviceRepaired=true; town.devicePosition={11902,3530}; town.clearanceSeconds=5.5F;
    town.roomEnemies["police"]={{10001,{300,230},4}}; town.openedDoors.insert("police:side");
    const auto saved=deserializeProfileEnvelope(serializeProfileEnvelope(profile,content.contentVersion()),content);
    ASSERT_TRUE(saved.profile)<<saved.message;
    EXPECT_EQ(profileStateFingerprint(*saved.profile),profileStateFingerprint(profile));
    EXPECT_FALSE(homeTownExpeditionReady(*saved.profile));
    auto resumed=*saved.profile;
    resumed.homeFounding.town.clearanceSeconds=kHomeTownClearTotalSeconds;
    EXPECT_TRUE(homeTownExpeditionReady(resumed));
    EXPECT_FALSE(resumed.homeFounding.town.depletedRooms.contains("police"));
    EXPECT_TRUE(validateProfileState(resumed,content).valid);
  }
}

TEST(HomeFoundingTest, FixedTownSearchFinitePerShopAndPoliceGrantOnceAcrossReload) {
  for (const auto room:{"repair","electronics","pharmacy","police","market"}) {
    auto profile=makeNewHomeProfile("town-search",content,kFixedHomeTownLayout);
    if (std::string_view(room)!="market") {
      auto &town=profile.homeFounding.town;
      town.roomId=room;
      town.hasPlayerPosition=true;
      town.playerPosition=findHomeTownRoom(room)->doors.front().insidePoint;
    }
    const bool police=std::string_view(room)=="police";
    if (police) {
      EXPECT_FALSE(homeTownSearch(profile,content,room).succeeded);
      const auto at=townSupplyPoint(kTownPoliceGun);
      profile.homeFounding.town.playerPosition=at;
      ASSERT_TRUE(operateHomeTownSupply(profile,content,kTownPoliceGun,"open",at).succeeded);
      for (int i=kTownPoliceGun;i<=kTownPoliceAmmo;++i) {
        ASSERT_TRUE(operateHomeTownSupply(profile,content,i,"identify",at).succeeded);
        ASSERT_TRUE(operateHomeTownSupply(profile,content,i,"take",at).succeeded);
      }
    } else {
      const auto result=homeTownSearch(profile,content,room);
      ASSERT_TRUE(result.succeeded)<<room<<" "<<result.message;
    }
    const auto saved=deserializeProfileEnvelope(serializeProfileEnvelope(profile,content.contentVersion()),content);
    ASSERT_TRUE(saved.profile)<<room<<" "<<saved.message;
    auto reloaded=*saved.profile;
    const auto before=profileStateFingerprint(reloaded);
    EXPECT_FALSE(homeTownSearch(reloaded,content,room).succeeded);
    EXPECT_EQ(before,profileStateFingerprint(reloaded));
    unsigned guns=0,rounds=0;
    for (const auto &[id,asset]:reloaded.assets.records()) {
      if (content.item(asset.definitionId).weaponUse) ++guns;
      if (content.item(asset.definitionId).ammunitionUse) rounds+=asset.quantity;
    }
    EXPECT_EQ(guns,police ? 1U : 0U);
    EXPECT_EQ(rounds,police ? 6U : 0U);
  }
}

TEST(HomeFoundingTest, FixedTownPoliceCanInjureAndRescueBeforeFounding) {
  raidline::test::TemporaryDirectory dir{"raidline-town-injury-"};
  GameFlow flow;
  flow.configurePersistence(dir.path());
  ASSERT_TRUE(flow.startNewGame("town-risk",true,kFixedHomeTownLayout));
  auto &world=flow.baseWorld();
  const auto &police=*findHomeTownRoom("police");
  ASSERT_TRUE(world.setTownRoom("police",police.doors.front().insidePoint));
  auto &session=flow.gameSession();
  auto progress=session.profile().homeFounding.town;
  progress.roomId="police";progress.hasPlayerPosition=true;
  progress.playerPosition=police.doors.front().insidePoint;
  ASSERT_TRUE(session.saveHomeTownProgress(progress).succeeded);
  bool damaged=false;
  for (int i=0;i<1800 && world.townRoom();++i) {
    ASSERT_FALSE(world.perimeterEnemies().empty());
    const auto &enemy=world.perimeterEnemies().front();
    ASSERT_TRUE(world.restorePlayerBody(enemy.position(),{1,0},0,0,true));
    flow.updateBase({},.05F);
    if (!damaged && session.profile().currentHealth<100) {
      damaged=true;
      ASSERT_TRUE(session.retryBaseDailySave()) << session.persistenceMessage();
      const auto saved=SaveRepository{dir.path()}.load(content);
      ASSERT_TRUE(saved.profile) << saved.message;
      EXPECT_EQ(saved.profile->currentHealth,session.profile().currentHealth);
      EXPECT_EQ(saved.profile->homeFounding.town.roomId,"police");
    }
  }
  EXPECT_TRUE(damaged)<<session.persistenceMessage();
  EXPECT_EQ(world.townRoom(),nullptr)<<session.persistenceMessage();
  EXPECT_FALSE(session.profile().homeFounding.established);
  EXPECT_EQ(session.profile().worldClock,WorldClockState{});
  EXPECT_TRUE(validateProfileState(session.profile(),content).valid);
}

TEST(HomeFoundingTest, AllPlotsEstablishOnceAndPreserveEveryAsset) {
  for (std::size_t i = 0; i < 3; ++i) {
    auto profile = fresh();
    const auto before = assets(profile);
    const auto highWater = profile.assets.nextAssetId();
    auto receipt = found(profile, i);
    ASSERT_TRUE(receipt.succeeded) << receipt.message;
    EXPECT_EQ(assets(profile), before);
    EXPECT_EQ(profile.assets.nextAssetId(), highWater);
    EXPECT_EQ(profile.homeFounding.plots.at(kFoundingRegion),
              homePlotDefinitions()[i].id);
    EXPECT_EQ(profile.basePopulation.ordinaryResidents, 8U);
    const auto fingerprint = profileStateFingerprint(profile);
    EXPECT_TRUE(found(profile, i).alreadyCommitted);
    EXPECT_FALSE(found(profile, (i + 1) % 3, "second").succeeded);
    EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
  }
}

TEST(HomeFoundingTest, RejectionsAreNonMutating) {
  auto profile = fresh();
  const auto fingerprint = profileStateFingerprint(profile);
  const auto &plot = homePlotDefinitions()[0];
  EXPECT_FALSE(executeHomeFounding(profile, content, "bad", kFoundingRegion,
                                   plot.corePosition, {profile.revision, "bad"})
                   .succeeded);
  EXPECT_FALSE(executeHomeFounding(profile, content, plot.id, kFoundingRegion,
                                   {0, 0}, {profile.revision, "far"})
                   .succeeded);
  EXPECT_FALSE(executeHomeFounding(profile, content, plot.id, kFoundingRegion,
                                   plot.corePosition,
                                   {profile.revision + 1, "stale"})
                   .succeeded);
  EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
  const auto deployed = executeDeploy(
      profile, content, {"r", "s", 1, MapDefinitionId{"map.v0.test"}},
      {profile.revision, "deploy"});
  EXPECT_FALSE(deployed.succeeded);
  EXPECT_EQ(profileStateFingerprint(profile), fingerprint);
}

TEST(HomeFoundingTest, LegacySaveKeepsBaseAndExactAssets) {
  auto profile = makeNewAlphaProfile("legacy-home", content);
  profile.stashLayoutVersion = 0U;
  const auto text =
      serializeProfileEnvelope(profile, content.contentVersion(), 44);
  auto restored = deserializeProfileEnvelope(text, content);
  ASSERT_TRUE(restored.profile) << restored.message;
  EXPECT_TRUE(restored.profile->homeFounding.established);
  EXPECT_TRUE(restored.profile->homeFounding.hintsDismissed);
  EXPECT_TRUE(restored.profile->homeFounding.plots.empty());
  EXPECT_EQ(profileStateFingerprint(profile),
            profileStateFingerprint(*restored.profile));
}

TEST(HomeFoundingTest, SelectionNeverRerollsPropsAndAllFacilitiesHaveSpace) {
  const auto survey =
      generateFoundingHomeRegionLayout(kFoundingRegion.value(), "survey");
  for (const auto &plot : homePlotDefinitions()) {
    auto profile = fresh();
    ASSERT_TRUE(executeHomeFounding(profile, content, plot.id, kFoundingRegion,
                                    plot.corePosition, {profile.revision, "x"})
                    .succeeded);
    const auto layout =
        generateFoundingHomeRegionLayout(kFoundingRegion.value(), plot.id);
    EXPECT_EQ(layout.props, survey.props);
    EXPECT_EQ(layout.roadCells, survey.roadCells);
    EXPECT_EQ(layout.baseParcel, plot.bounds);
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(), {}, std::string{plot.id});
    for (const auto &facility : world.facilities()) {
      const auto access = baseFacilityAccessGeometry(facility);
      for (const auto &blocker : layout.movementBlockers) {
        EXPECT_FALSE(
            isCollision(facility.bounds, Rect{blocker.position, blocker.size}))
            << plot.id;
        EXPECT_FALSE(
            isCollision(Rect{access.workZone.position, access.workZone.size},
                        Rect{blocker.position, blocker.size}))
            << plot.id << " facility " << static_cast<int>(facility.kind)
            << " blocker " << blocker.position.x << "," << blocker.position.y;
      }
    }
  }
}

TEST(HomeFoundingTest,
     ProductionNewFlowPausesSurveyAndRestoresAcrossProcesses) {
  const auto dir =
      std::filesystem::temp_directory_path() /
      ("raidline-founding-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  {
    GameFlow flow;
    flow.configurePersistence(dir);
    ASSERT_TRUE(flow.startNewGame("flow-found", true));
    EXPECT_TRUE(flow.baseWorld().surveying());
    EXPECT_TRUE(flow.baseWorld().canAccessStash());
    // Establish the new body/effect DTO before measuring survey clock inactivity.
    flow.updateBase({},0);
    const auto before = profileStateFingerprint(flow.gameSession().profile());
    for (int i = 0; i < 100; ++i) {
      flow.updateBase({}, 0.1F);
      flow.gameSession().advanceBaseWorldClock(1.0F);
    }
    EXPECT_EQ(profileStateFingerprint(flow.gameSession().profile()), before);
  } // Join the checkpoint writer before another flow owns this directory.
  {
    GameFlow reload;
    reload.configurePersistence(dir);
    ASSERT_TRUE(reload.continueGame());
    EXPECT_TRUE(reload.baseWorld().surveying());
    EXPECT_TRUE(reload.baseWorld().perimeterEnemies().empty());
  }
  std::filesystem::remove_all(dir);
}

TEST(HomeFoundingTest, SurveyCannotOperateBaseOrHideOperatingState) {
  auto profile = fresh();
  const auto hash = profileStateFingerprint(profile);
  EXPECT_FALSE(queryBaseRest(profile, {1U}).canCommit);
  static_cast<void>(synchronizeBaseDailySystemsThrough(profile, content));
  EXPECT_EQ(profileStateFingerprint(profile), hash);
  profile.baseConstruction.workshopLevel = 1;
  EXPECT_FALSE(validateProfileState(profile, content).valid);
  profile = fresh();
  profile.baseResources.pool.food = 1;
  EXPECT_FALSE(validateProfileState(profile, content).valid);
  profile = fresh();
  ++profile.worldClock.elapsedWorldMinutes;
  EXPECT_FALSE(validateProfileState(profile, content).valid);
  profile = fresh();
  profile.homeFounding.layoutVersion = 123;
  EXPECT_FALSE(validateProfileState(profile, content).valid);
}

TEST(HomeFoundingTest, GroundItemsBlockBurialAndStayAtTheirExactLocations) {
  auto profile = fresh();
  const auto &plot = homePlotDefinitions()[0];
  const auto id = profile.assets.create(
      content.item(alpha_content::ammunition),
      BaseGroundAssetLocation{kFoundingRegion, plot.corePosition}, 2);
  const auto before = profileStateFingerprint(profile);
  EXPECT_FALSE(found(profile).succeeded);
  EXPECT_EQ(profileStateFingerprint(profile), before);
  profile.assets.findMutable(id)->location =
      BaseGroundAssetLocation{kFoundingRegion, {3000, 2400}};
  const auto beforeAssets = assets(profile);
  ASSERT_TRUE(found(profile).succeeded);
  EXPECT_EQ(assets(profile), beforeAssets);
}

TEST(HomeFoundingTest, SaveFailureLeavesSurveyBudgetAndRevisionUnchanged) {
  const auto dir =
      std::filesystem::temp_directory_path() /
      ("raidline-founding-failure-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  GameSession session;
  session.configurePersistence(dir);
  ASSERT_TRUE(session.startNewProfile("save-failure", true));
  const auto before = profileStateFingerprint(session.profile());
  std::filesystem::create_directory(dir / "profile.tmp.json");
  const auto &plot = homePlotDefinitions()[1];
  EXPECT_FALSE(
      session.establishHome(plot.id, kFoundingRegion, plot.corePosition));
  EXPECT_EQ(profileStateFingerprint(session.profile()), before);
  std::filesystem::remove(dir / "profile.tmp.json");
  ASSERT_TRUE(
      session.establishHome(plot.id, kFoundingRegion, plot.corePosition));
  ASSERT_TRUE(session.dismissHomeHints());
  GameSession reloaded;
  reloaded.configurePersistence(dir);
  ASSERT_TRUE(reloaded.continueProfile());
  EXPECT_TRUE(reloaded.profile().homeFounding.established);
  EXPECT_TRUE(reloaded.profile().homeFounding.hintsDismissed);
  EXPECT_EQ(profileStateFingerprint(reloaded.profile()),
            profileStateFingerprint(session.profile()));
  std::filesystem::remove_all(dir);
}

TEST(HomeFoundingTest, FirstRaidAllOutcomesAndPendingRecoveryKeepChosenPlot) {
  for (const auto outcome :
       {RaidResultOutcome::Extracted, RaidResultOutcome::PlayerDead,
        RaidResultOutcome::ActiveQuit}) {
    auto profile = fresh();
    ASSERT_TRUE(found(profile, 1).succeeded);
    const auto state = profile.homeFounding;
    const auto deployed = executeDeploy(
        profile, content,
        {"first", "settlement", 100, MapDefinitionId{"map.v0.test"}},
        {profile.revision, "deploy"});
    ASSERT_TRUE(deployed.succeeded) << deployed.message;
    const auto pending = deserializeProfileEnvelope(
        serializeProfileEnvelope(profile, content.contentVersion()), content);
    ASSERT_TRUE(pending.profile) << pending.message;
    auto rolled = *pending.profile;
    ASSERT_TRUE(rollbackPendingRaidToBase(rolled, content).succeeded);
    EXPECT_EQ(rolled.homeFounding, state);
    const auto settled =
        settlePendingRaid(profile, content, "settlement", outcome);
    ASSERT_TRUE(settled.succeeded)
        << settled.message << " outcome " << static_cast<int>(outcome);
    EXPECT_EQ(profile.homeFounding, state);
    EXPECT_TRUE(settlePendingRaid(profile, content, "settlement", outcome)
                    .alreadyCommitted);
  }
}

TEST(HomeFoundingTest, LegacyPendingRaidRemainsFrozenAfterSchema44Load) {
  auto profile = makeNewAlphaProfile("legacy-pending", content);
  profile.stashLayoutVersion = 0U;
  ASSERT_TRUE(
      executeDeploy(profile, contentBeforeRaidBackpackRecovery(),
                    {"old", "old-settle", 101, MapDefinitionId{"map.v0.test"}},
                    {profile.revision, "deploy"})
          .succeeded);
  auto restored = deserializeProfileEnvelope(
      serializeProfileEnvelope(profile, content.contentVersion(), 44), content);
  ASSERT_TRUE(restored.profile) << restored.message;
  EXPECT_EQ(profileStateFingerprint(profile),
            profileStateFingerprint(*restored.profile));
  EXPECT_TRUE(restored.profile->homeFounding.plots.empty());
}

TEST(HomeFoundingTest, MovingRegionalBaseNeverForgetsTheOriginalLocalPlot) {
  auto profile = fresh();
  ASSERT_TRUE(found(profile, 2).succeeded);
  const RegionalBaseSiteDefinitionId ash{
      "regional_base_site.ashworks_logistics_yard"};
  profile.regionalOperations.baseSites.at(ash).unlocked = true;
  auto &outpost = profile.regionalOperations.outposts.at(
      RegionalOutpostDefinitionId{"regional_outpost.ashworks_logistics_yard"});
  outpost.unlocked = true;
  outpost.established = true;
  profile.baseConstruction.kitchenWaterLevel = 1;
  profile.baseConstruction
      .facilities[BaseFacilityDefinitionId{"base_facility.kitchen_water"}] =
      BaseConstructionState::FacilityPlacement::Installed;
  initializeBaseFacilityLayouts(profile, content);
  const auto selected = profile.homeFounding;
  auto receipt =
      executeBaseMigration(profile, content, {ash}, {profile.revision, "away"});
  ASSERT_TRUE(receipt.succeeded) << receipt.message;
  receipt = executeBaseMigration(profile, content, {kFoundingRegion},
                                 {profile.revision, "back"});
  ASSERT_TRUE(receipt.succeeded) << receipt.message;
  EXPECT_EQ(profile.homeFounding, selected);
}

TEST(HomeFoundingTest, CampAndEveryPlotAreWalkablyConnectedWithActorClearance) {
  // A conservative 40-unit test grid, expanded by the full player body.
  // Production movement continues to use the existing swept collision code.
  constexpr int columns = 200, rows = 75;
  const auto layout =
      generateFoundingHomeRegionLayout(kFoundingRegion.value(), "survey");
  std::vector<bool> blocked(columns * rows), reached(columns * rows);
  for (int y = 0; y < rows; ++y)
    for (int x = 0; x < columns; ++x) {
      const Rect body{
          {static_cast<float>(x * 40), static_cast<float>(y * 40 - 6)},
          {40, 52}};
      for (const auto &obstacle : layout.movementBlockers)
        if (isCollision(body, Rect{obstacle.position, obstacle.size})) {
          blocked[y * columns + x] = true;
          break;
        }
    }
  const auto cell = [](Vec2 p) {
    return static_cast<int>(p.y / 40) * columns + static_cast<int>(p.x / 40);
  };
  std::queue<int> queue;
  const int start = cell({2940, 2110});
  ASSERT_FALSE(blocked[start]);
  reached[start] = true;
  queue.push(start);
  while (!queue.empty()) {
    const int current = queue.front();
    queue.pop();
    const int x = current % columns, y = current / columns;
    for (const auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
      const int nx = x + dx, ny = y + dy;
      if (nx < 0 || ny < 0 || nx >= columns || ny >= rows)
        continue;
      const int n = ny * columns + nx;
      if (!blocked[n] && !reached[n]) {
        reached[n] = true;
        queue.push(n);
      }
    }
  }
  for (const auto &plot : homePlotDefinitions())
    EXPECT_TRUE(reached[cell(plot.corePosition)]) << plot.id;
}

TEST(HomeFoundingTest, RealMovementCanInspectFoundAndUseTheSelectedBase) {
  GameFlow flow;
  ASSERT_TRUE(flow.startNewGame("real-flow", true));
  auto walk = [&](Vec2 target) {
    for (int i = 0; i < 2000; ++i) {
      const auto pos = flow.baseWorld().playerPosition();
      const Vec2 center{pos.x + 20, pos.y + 26};
      const float dx = target.x - center.x, dy = target.y - center.y;
      if (std::abs(dx) <= 18 && std::abs(dy) <= 18)
        return true;
      BaseInput input{};
      input.moveLeft = dx < -18;
      input.moveRight = dx > 18;
      input.moveUp = dy < -18;
      input.moveDown = dy > 18;
      flow.updateBase(input, 0.05F);
    }
    ADD_FAILURE() << "Stopped at " << flow.baseWorld().playerPosition().x << ","
                  << flow.baseWorld().playerPosition().y;
    return false;
  };
  ASSERT_TRUE(walk({2960, 2360}));
  EXPECT_FALSE(flow.baseWorld().canAccessStash());
  ASSERT_TRUE(walk({4160, 2360}));
  ASSERT_TRUE(walk(homePlotDefinitions()[1].corePosition));
  ASSERT_TRUE(flow.establishHome(homePlotDefinitions()[1].id));
  EXPECT_EQ(flow.baseWorld().baseParcel(), homePlotDefinitions()[1].bounds);
  EXPECT_TRUE(flow.baseWorld().canAccessStash());
  EXPECT_FALSE(flow.baseWorld().surveying());
  EXPECT_TRUE(flow.openBaseFacilityForManagement(BaseFacilityKind::Workshop));
  flow.closeBaseFacility();
  ASSERT_TRUE(flow.deploy());
  EXPECT_EQ(flow.state(), GameFlowState::Raid);
  ASSERT_TRUE(flow.returnToMainMenu());
}

namespace {
std::string signedEnvelope(nlohmann::json envelope) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char c : envelope["payload"].dump()) {
      hash ^= c;
      hash *= 1099511628211ULL;
    }
    std::string checksum(16, '0');
    constexpr char hex[] = "0123456789abcdef";
    for (int i = 15; i >= 0; --i) {
      checksum[i] = hex[hash & 15];
      hash >>= 4;
    }
    envelope["payload_checksum"] = checksum;
    return envelope.dump();
}
} // namespace

TEST(HomeFoundingTest, FixedTownValidatesTheFinalBodyPositionBeforeChoosingASaveSlot) {
  auto profile = makeNewHomeProfile("town-recovery", content, kFixedHomeTownLayout);
  const auto &room = *findHomeTownRoom("food");
  auto &town = profile.homeFounding.town;
  town.roomId = room.id;
  town.hasPlayerPosition = true;
  town.playerPosition = room.doors.front().insidePoint;
  auto &body = profile.basePlayerEffects.emplace();
  body.scope = {WeaponActionActivity::BaseDaily, kFoundingRegion, std::string{kFoundingRegion.value()}};
  body.worldSize = room.size;
  // The body may have moved since the town anchor was recorded.
  body.playerPosition = {204, 360};
  const auto good = nlohmann::json::parse(serializeProfileEnvelope(profile, content.contentVersion()));
  ASSERT_TRUE(deserializeProfileEnvelope(good.dump(), content).profile);

  auto bad = good;
  bad["payload"]["base_player_effects"]["world_size"]["x"] = room.size.x + 1;
  EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(bad), content).profile);
  bad = good;
  // Only the effects checkpoint puts the body inside the shelf.
  bad["payload"]["base_player_effects"]["player_position"] = {{"x", 140}, {"y", 366}};
  const auto blocked = signedEnvelope(bad);
  EXPECT_FALSE(deserializeProfileEnvelope(blocked, content).profile);

  raidline::test::TemporaryDirectory dir;
  dir.claim("raidline-town-", "blocked-body");
  const SaveRepository store{dir.path()};
  std::ofstream{store.primaryPath()} << blocked;
  std::ofstream{store.backupPath()} << good.dump();
  GameFlow flow;
  flow.configurePersistence(dir.path());
  ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
  EXPECT_EQ(flow.gameSession().lastSaveLoadStatus(), SaveLoadStatus::RecoveredBackup);
  ASSERT_EQ(flow.baseWorld().townRoom(), &room);
  EXPECT_EQ(flow.baseWorld().playerPosition().x, body.playerPosition.x);
  EXPECT_EQ(flow.baseWorld().playerPosition().y, body.playerPosition.y);
}

TEST(HomeFoundingTest, FixedTownRejectsUnrestorableSavesAndRecoversIndoorBackup) {
  auto profile=makeNewHomeProfile("town-backup",content,kFixedHomeTownLayout);
  const auto &food=*findHomeTownRoom("food");
  auto &town=profile.homeFounding.town;
  town.roomId=food.id;
  town.hasPlayerPosition=true;
  town.playerPosition=food.doors.front().insidePoint;
  town.supply.opened[0]=true;
  town.supply.known[0]=true;
  town.supply.remaining[0]=0;
  const auto original=nlohmann::json::parse(
      serializeProfileEnvelope(profile,content.contentVersion()));
  ASSERT_TRUE(deserializeProfileEnvelope(signedEnvelope(original),content).profile);
  auto corrupt=original;
  corrupt["payload"]["home_founding"].erase("town");
  EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(corrupt),content).profile);
  corrupt=original;
  auto &state=corrupt["payload"]["home_founding"]["town"];
  state["has_position"]=false;
  EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(corrupt),content).profile);
  state["has_position"]=true;
  state["player_x"]=food.size.x+1;
  EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(corrupt),content).profile);
  // The center is outside the shelf, but the player's feet overlap it.
  state["player_x"]=188;
  state["player_y"]=390;
  EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(corrupt),content).profile);

  raidline::test::TemporaryDirectory dir;
  dir.claim("raidline-town-","invalid-arrival");
  const SaveRepository store{dir.path()};
  std::ofstream{store.primaryPath()} << signedEnvelope(corrupt);
  EXPECT_EQ(store.load(content).status,SaveLoadStatus::Failed);
  std::ofstream{store.backupPath()} << original.dump();
  const auto recovered=store.load(content);
  ASSERT_EQ(recovered.status,SaveLoadStatus::RecoveredBackup);
  ASSERT_TRUE(recovered.profile);
  EXPECT_EQ(recovered.profile->homeFounding.town,town);
  GameFlow flow;
  flow.configurePersistence(dir.path());
  ASSERT_TRUE(flow.continueGame()) << flow.gameSession().persistenceMessage();
  EXPECT_EQ(flow.baseWorld().townRoom(),&food);
  EXPECT_EQ(flow.gameSession().profile().homeFounding.town,town);
}

TEST(HomeFoundingTest, LegacyTownSupplyMigratesOnceWithoutUnlockingStockroom) {
  auto profile=makeNewHomeProfile("old-food",content,kFixedHomeTownLayout);
  const auto &plot=homePlotDefinitions(kFixedHomeTownLayout).front();
  ASSERT_TRUE(executeHomeFounding(profile,content,plot.id,kFoundingRegion,plot.corePosition,
                                  {profile.revision,"old-house"}).succeeded);
  auto &town=profile.homeFounding.town;
  town.roomId="food";
  town.hasPlayerPosition=true;
  town.playerPosition=townSupplyPoint(0);
  auto &body=profile.basePlayerEffects.emplace();
  body.scope={WeaponActionActivity::BaseDaily,kFoundingRegion,std::string{kFoundingRegion.value()}};
  body.worldSize=findHomeTownRoom("food")->size;
  body.playerPosition={204,360};
  const auto current=nlohmann::json::parse(serializeProfileEnvelope(profile,content.contentVersion()));
  for (const bool depleted:{false,true}) {
    auto old=current;
    auto &v=old["payload"]["home_founding"]["town"];
    v.erase("supply_version");
    v.erase("supply");
    v["player_x"]=180;
    v["player_y"]=200;
    if (depleted) {
      v["depleted"]={"food"};
      v["returned_food"]=true;
    }
    auto &effect=old["payload"]["base_player_effects"];
    effect["world_size"]={{"x",720},{"y",540}};
    effect["player_position"]={{"x",280},{"y",360}};
    const auto read=deserializeProfileEnvelope(signedEnvelope(old),content);
    ASSERT_TRUE(read.profile)<<read.message;
    const auto &migrated=read.profile->homeFounding.town;
    EXPECT_EQ(migrated.returnedFood,depleted);
    EXPECT_FALSE(migrated.depletedRooms.contains("food"));
    EXPECT_TRUE(townSupplyPositionValid(migrated.playerPosition,false));
    EXPECT_FALSE(townSupplyInStock(migrated.playerPosition));
    ASSERT_TRUE(read.profile->basePlayerEffects);
    const auto pos=read.profile->basePlayerEffects->playerPosition;
    EXPECT_TRUE(townSupplyPositionValid({pos.x+20,pos.y+26},false));
    for (std::size_t i=0; i<6; ++i) {
      const bool taken=depleted && i<3;
      EXPECT_EQ(migrated.supply.known[i],taken);
      EXPECT_EQ(migrated.supply.remaining[i],taken?0:1);
    }
    const auto restored=deserializeProfileEnvelope(
        serializeProfileEnvelope(*read.profile,content.contentVersion()),content);
    ASSERT_TRUE(restored.profile)<<restored.message;
    EXPECT_EQ(profileStateFingerprint(*restored.profile),profileStateFingerprint(*read.profile));
  }
}

TEST(HomeFoundingTest, TownSupplyCorruptionNeverResetsLootOrAdmitsAClosedStockroom) {
  auto profile=makeNewHomeProfile("supply-invalid",content,kFixedHomeTownLayout);
  auto &town=profile.homeFounding.town;
  town.roomId="food";
  town.hasPlayerPosition=true;
  town.playerPosition=townSupplyPoint(0);
  const auto original=nlohmann::json::parse(serializeProfileEnvelope(profile,content.contentVersion()));
  for (int test=0;test<9;++test) {
    auto corrupt=original;
    auto &v=corrupt["payload"]["home_founding"]["town"];
    auto &s=v["supply"];
    auto &slot=s["containers"]["food.island_left"];
    switch(test) {
      case 0: v.erase("supply"); break;
      case 1: s["door_broken"]=true; break;
      case 2: s["attempts"]=-1; break;
      case 3: slot["remaining"]=0; break;
      case 4: slot["remaining"]=2; break;
      case 5: slot["known"]=true; break;
      case 6: s["containers"]["food.stock_boxes"]["opened"]=true; break;
      case 7: v["player_x"]=townSupplyPoint(4).x; v["player_y"]=townSupplyPoint(4).y; break;
      case 8: v["supply_version"]=3; break;
    }
    EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(corrupt),content).profile) << test;
  }
}

TEST(HomeFoundingTest,
     MalformedFoundingSavesAreRejectedEvenWithValidChecksums) {
  auto profile = fresh();
  ASSERT_TRUE(found(profile).succeeded);
  const auto original = nlohmann::json::parse(
      serializeProfileEnvelope(profile, content.contentVersion()));
  auto corrupt = original;
  corrupt["payload"]["home_founding"]["plots"][0]["plot"] = "home_plot.unknown";
  EXPECT_FALSE(
      deserializeProfileEnvelope(signedEnvelope(corrupt), content).profile);
  corrupt = original;
  const auto duplicate = corrupt["payload"]["home_founding"]["plots"][0];
  corrupt["payload"]["home_founding"]["plots"].push_back(duplicate);
  EXPECT_FALSE(
      deserializeProfileEnvelope(signedEnvelope(corrupt), content).profile);
  corrupt = original;
  corrupt["payload"]["home_founding"]["established"] = false;
  EXPECT_FALSE(
      deserializeProfileEnvelope(signedEnvelope(corrupt), content).profile);
  corrupt = original;
  corrupt["payload"]["home_founding"]["layout_version"] = 99;
  EXPECT_FALSE(
      deserializeProfileEnvelope(signedEnvelope(corrupt), content).profile);
  const auto text = original.dump();
  EXPECT_FALSE(
      deserializeProfileEnvelope(text.substr(0, text.size() / 2), content)
          .profile);
  profile.stashLayoutVersion = 0U;
  EXPECT_THROW(static_cast<void>(serializeProfileEnvelope(
                   profile, content.contentVersion(), 44)),
               std::invalid_argument);
}

TEST(HomeFoundingTest, ExistingConstructionAndPerimeterUseSelectedGeometry) {
  auto profile = fresh();
  ASSERT_TRUE(found(profile, 2).succeeded);
  const auto &plot = homePlotDefinitions()[2];
  for (int i = 0; i < 2; ++i) {
    const auto &definition =
        content.item(ItemDefinitionId{"item.loot.scrap_parts"});
    const auto origin =
        findFirstProfileFit(profile, content, ProfileContainerId::stash(),
                            definition, ItemOrientation::Degrees0);
    ASSERT_TRUE(origin);
    const auto id = profile.assets.create(
        definition, StoredAssetLocation{ProfileContainerId::stash(), *origin});
    ASSERT_TRUE(executeConstructionMaterialContribution(
                    profile, content, {id},
                    {profile.revision, "scrap" + std::to_string(i)})
                    .succeeded);
  }
  ASSERT_TRUE(executeStartBaseConstruction(
                  profile, content,
                  {BaseConstructionProjectDefinitionId{
                      "base_construction.kitchen_water.level_1"}},
                  {profile.revision, "kitchen"})
                  .succeeded);
  static_cast<void>(advanceWorldClock(profile.worldClock, 480U));
  ASSERT_TRUE(applyBaseConstructionThrough(profile, content).completed);
  EXPECT_TRUE(validateProfileState(profile, content).valid);
  const auto layout =
      generateFoundingHomeRegionLayout(kFoundingRegion.value(), plot.id);
  const auto perimeter = ensureHomePerimeterSnapshot(
      profile, content,
      {kFoundingRegion, layout.worldSize, plot.bounds, layout.movementBlockers},
      {profile.revision, "perimeter"});
  ASSERT_TRUE(perimeter.succeeded) << perimeter.message;
  for (const auto &enemy :
       profile.homePerimeter.sites.at(kFoundingRegion).enemies)
    EXPECT_EQ(queryHomeRegionSafetyZone(enemy.position, plot.bounds),
              HomeRegionSafetyZone::Perimeter);
  EXPECT_NE(queryHomeRegionSafetyZone(homePlotDefinitions()[0].corePosition,
                                      plot.bounds),
            HomeRegionSafetyZone::SafeCore);
  EXPECT_EQ(profile.homeFounding.plots.at(kFoundingRegion), plot.id);
}

// V3 is selected by the real New Game command. Keep the earlier survey
// factory available to exercise V2 saves without manufacturing migrations.
TEST(HomeFoundingTest, FixedTownColdStartAndEveryPlotRoundTrip)
{
    GameFlow game;
    ASSERT_TRUE(game.startNewGame("town-new",true,kFixedHomeTownLayout));
    const auto &profile=game.gameSession().profile();
    const auto &world=game.baseWorld();
    EXPECT_EQ(profile.homeFounding.layoutVersion,kFixedHomeTownLayout);
    EXPECT_EQ(world.layout().layoutVersion,kFixedHomeTownLayout);
    EXPECT_LT(world.playerPosition().x,500.F);
    EXPECT_NEAR(world.playerPosition().y,world.worldSize().y/2.F,200.F);
    const auto knife=equippedAsset(profile,EquipmentSlotKind::QuickMelee);
    ASSERT_TRUE(knife);
    EXPECT_EQ(profile.assets.find(*knife)->definitionId,alpha_content::utilityKnife);
    for (const auto &[id,asset] : profile.assets.records()) {
        const auto &item=content.item(asset.definitionId);
        EXPECT_FALSE(item.weaponUse || item.magazineUse || item.ammunitionUse) << id;
    }
    const auto &plots=homePlotDefinitions(kFixedHomeTownLayout);
    for (const auto &plot : plots) {
        auto selected=profile;
        const auto accepted=executeHomeFounding(selected,content,plot.id,kFoundingRegion,plot.corePosition,
            {selected.revision,"town-test-choose"});
        ASSERT_TRUE(accepted.succeeded) << plot.id << " " << accepted.message;
        EXPECT_EQ(assets(selected),assets(profile));
        const auto other=executeHomeFounding(selected,content,plots.front().id,kFoundingRegion,
            plots.front().corePosition,{selected.revision,"town-test-second"});
        EXPECT_FALSE(other.succeeded);
        const auto restored=deserializeProfileEnvelope(
            serializeProfileEnvelope(selected,content.contentVersion()),content);
        ASSERT_TRUE(restored.profile) << restored.message;
        EXPECT_EQ(restored.profile->homeFounding.layoutVersion,kFixedHomeTownLayout);
        EXPECT_EQ(restored.profile->homeFounding.plots.at(kFoundingRegion),plot.id);
    }
}

TEST(HomeFoundingTest, PreSurvivalTownKeepsLootAndInvalidNewStateCannotRefill) {
    auto p=makeNewHomeProfile("previous-town",content,kFixedHomeTownLayout);
    auto &town=p.homeFounding.town;
    town.supply.opened[0]=town.supply.known[0]=true;
    town.supply.remaining[0]=0;
    town.depletedRooms.emplace("repair");
    auto envelope=nlohmann::json::parse(serializeProfileEnvelope(p,content.contentVersion()));
    auto &saved=envelope["payload"]["home_founding"]["town"];
    for (int test=0;test<8;++test) {
        auto invalid=envelope;
        auto &v=invalid["payload"]["home_founding"]["town"];
        auto &s=v["survival"];
        switch (test) {
            case 0: s.erase("health_limit"); break;
            case 1: s["health_limit"]=99; break; // Current health exceeds the damaged cap.
            case 2: s["health_limit"]=4294967396ULL; break;
            case 3: s["deprivation_seconds"]=30; break;
            case 4: s["deprivation_seconds"]=1; break; // Neither need is empty.
            case 5: s["stamina_limit"]=101; break;
            case 6: v["emergency_meal_issued"]="false"; break;
            case 7: v["survival_version"]=1; break;
        }
        EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(invalid),content).profile)<<test;
    }
    saved.erase("emergency_meal_issued");
    auto first=envelope;
    auto &v1=first["payload"]["home_founding"]["town"];
    v1["survival_version"]=1;
    v1["survival"]={{"satiety",10.0},{"water",0.0},{"stamina",32.0},{"delay",.5},{"winded",false}};
    auto migrated=deserializeProfileEnvelope(signedEnvelope(first),content);
    ASSERT_TRUE(migrated.profile)<<migrated.message;
    const auto &restored=migrated.profile->homeFounding.town;
    EXPECT_EQ(restored.survival.staminaLimit,60);
    EXPECT_EQ(restored.survival.stamina,32);
    EXPECT_EQ(restored.survival.deprivationSeconds,0);
    EXPECT_EQ(restored.survival.effectiveHealthLimit,100);
    EXPECT_FALSE(restored.emergencyMealIssued);
    EXPECT_EQ(restored.supply,town.supply);
    saved["survival"]["stamina"]=140;
    EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(envelope),content).profile);
    saved.erase("survival");
    EXPECT_FALSE(deserializeProfileEnvelope(signedEnvelope(envelope),content).profile);
    saved.erase("survival_version");
    auto old=deserializeProfileEnvelope(signedEnvelope(envelope),content);
    ASSERT_TRUE(old.profile)<<old.message;
    EXPECT_EQ(old.profile->homeFounding.town,town);
    EXPECT_EQ(old.profile->homeFounding.town.survival,PlayerSurvival{});
}

TEST(HomeFoundingTest, SurvivalFiveSourcesRequireActualApproachAndRetainProgress) {
    for (int i=7;i<=11;++i) {
        auto p=makeNewHomeProfile("room-supply",content,kFixedHomeTownLayout);
        auto &t=p.homeFounding.town;
        t.roomId=i<=8?"house":i==9?"tools":"clothes";
        t.hasPlayerPosition=true;
        t.playerPosition=findHomeTownRoom(t.roomId)->doors.front().insidePoint;
        EXPECT_FALSE(homeTownSearch(p,content,t.roomId).succeeded);
        EXPECT_FALSE(operateHomeTownSupply(p,content,i,"open",t.playerPosition).succeeded);
        if (i==8 || i==11) EXPECT_FALSE(survivalVisible(t.roomId,t.playerPosition,townSupplyPoint(i)));
        t.playerPosition=townSupplyPoint(i);
        EXPECT_FALSE(operateHomeTownSupply(p,content,6,"hit",t.playerPosition,500).succeeded);
        for (const auto verb:{"open","identify","take"}) {
            const auto result=operateHomeTownSupply(p,content,i,verb,t.playerPosition);
            ASSERT_TRUE(result.succeeded)<<i<<verb<<result.message;
        }
        auto saved=deserializeProfileEnvelope(serializeProfileEnvelope(p,content.contentVersion()),content);
        ASSERT_TRUE(saved.profile)<<saved.message;
        auto &next=*saved.profile;
        EXPECT_FALSE(operateHomeTownSupply(next,content,i,"take",t.playerPosition).succeeded);
        EXPECT_EQ(next.homeFounding.town.supply.remaining[i],0);
        EXPECT_EQ(next.homeFounding.town.supply.remaining[0],1);
    }
}

TEST(HomeFoundingTest, OldOccupiedSupermarketMigratesWithoutRefillingCaches) {
    auto p=makeNewHomeProfile("old-town",content,kFixedHomeTownLayout);
    auto doc=nlohmann::json::parse(serializeProfileEnvelope(p,content.contentVersion()));
    auto &t=doc["payload"]["home_founding"]["town"];
    t["supply_version"]=1;
    t["supply"].erase("radio_contact");
    for (std::size_t i=7;i<kTownSupplyKeys.size();++i)
        t["supply"]["containers"].erase(std::string{kTownSupplyKeys[i]});
    for (auto &slot:t["supply"]["containers"]) slot.erase("deposits");
    t["depleted"]={"house","supermarket","clothes"};
    t["room"]="supermarket"; t["has_position"]=true;
    t["player_x"]=930; t["player_y"]=670;
    t["opened_doors"]={"supermarket/front"};
    auto result=deserializeProfileEnvelope(signedEnvelope(doc),content);
    ASSERT_TRUE(result.profile)<<result.message;
    const auto &town=result.profile->homeFounding.town;
    EXPECT_EQ(town.roomId,"tools");
    EXPECT_TRUE(town.openedDoors.contains("tools/front"));
    for (int i:{7,9,10}) EXPECT_EQ(town.supply.remaining[i],0);
    EXPECT_EQ(town.supply.remaining[8],1);
    EXPECT_TRUE(validHomeTownProgress(result.profile->homeFounding));
}

TEST(HomeFoundingTest, SurvivalGroundSearchRespectsThresholdAndSharedWall) {
    EXPECT_FALSE(survivalGroundReachable("house",{518,200},{586,200}));
    EXPECT_FALSE(survivalGroundReachable("house",{594,334},{594,272}));
    EXPECT_TRUE(survivalGroundReachable("house",{594,270},{594,248}));
    EXPECT_FALSE(survivalGroundReachable("clothes",{574,298},{574,226}));
    EXPECT_TRUE(survivalGroundReachable("clothes",{574,232},{574,200}));
}
