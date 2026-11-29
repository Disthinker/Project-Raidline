#include <gtest/gtest.h>

#include "gameplay_world.h"

#include <algorithm>

namespace
{
RaidWorldConfig birdWorld(Vec2 site = {220, 220})
{
    RaidWorldConfig config;
    config.worldSize = {2500, 1400};
    config.playerSpawn = {100, 200};
    config.extractionPoint = {{2260, 1240}, {100, 100}};
    config.urbanWildlifeHabitats = {{0x77112233U, site, true, 1, 1}};
    return config;
}

void expectTakeoff(const GameplayWorld &world)
{
    const auto birds = world.urbanWildlife();
    ASSERT_EQ(birds.size(), 2U);
    for (const auto &bird : birds)
    {
        EXPECT_EQ(bird.state, RaidUrbanBirdState::Takeoff);
        EXPECT_FALSE(bird.grounded);
    }
}
}

TEST(RaidUrbanWildlifeIntegrationTest, OnlyConfiguredWorldPublishesSmallFeedingGroup)
{
    auto config = birdWorld();
    GameplayWorld world{config};
    auto birds = world.urbanWildlife();
    ASSERT_EQ(birds.size(), 2U);
    EXPECT_EQ(birds[0].species, RaidUrbanBirdSpecies::Crow);
    EXPECT_EQ(birds[1].species, RaidUrbanBirdSpecies::Sparrow);
    for (const auto &bird : birds) EXPECT_TRUE(bird.grounded);
    config.urbanWildlifeHabitats.clear();
    EXPECT_TRUE(GameplayWorld{config}.urbanWildlife().empty());
}

TEST(RaidUrbanWildlifeIntegrationTest, WalkingPlayerScaresBirdsButReadingMapAndInventoryDoNot)
{
    GameplayWorld world{birdWorld()};
    GameplayInput input;
    input.freezeObservationDirection = true;
    world.update(input, 0.2F);
    input.freezeObservationDirection = false;
    input.inventoryOpen = true;
    world.update(input, 0.2F);
    ASSERT_TRUE(world.urbanWildlife().front().grounded);
    input.inventoryOpen = false;
    input.moveRight = true;
    world.update(input, 0.016F);
    expectTakeoff(world);
}

TEST(RaidUrbanWildlifeIntegrationTest, NearbyEnemyAndFlyingProjectileStartleWithoutThePlayer)
{
    auto config = birdWorld({650, 220});
    config.initialEnemies = {{{650, 220}, {20, 20}, 5}};
    GameplayWorld enemyWorld{config};
    enemyWorld.update({}, 0.016F);
    expectTakeoff(enemyWorld);

    config.initialEnemies.clear();
    config.grenadeEnabled = true;
    GameplayWorld thrownWorld{config};
    RaidGrenadeRuntime grenade;
    GrenadeLanding landing{{400, 240}, {770, 240}, thrownWorld.activeRaidSpaceId(), {}, "grenade.independent"};
    landing.use.range = 400.0F;
    ASSERT_TRUE(grenade.start(landing));
    thrownWorld.commitGrenade(std::move(grenade));
    thrownWorld.update({}, 0.20F);
    expectTakeoff(thrownWorld);
}

TEST(RaidUrbanWildlifeIntegrationTest, OtherSpaceFlightCannotHideCurrentSpaceSmokeCrossing)
{
    auto config = birdWorld({650, 220});
    config.grenadeEnabled = true;
    GameplayWorld world{config};
    RaidGrenadeRuntime grenade;
    ASSERT_TRUE(grenade.start({{400, 240}, {770, 240}, RaidSpaceDefinitionId{"space.interior.other"},
        {}, "grenade.foreign"}));
    world.commitGrenade(std::move(grenade));
    RaidSmokeRuntime smoke;
    ASSERT_TRUE(smoke.start({{400, 240}, {770, 240}, world.activeRaidSpaceId(), {}}));
    world.commitSmoke(std::move(smoke));
    world.update({}, 0.20F);
    expectTakeoff(world);
}

TEST(RaidUrbanWildlifeIntegrationTest, TeammateHoldFireIsQuietAndSuccessfulShotScaresFlock)
{
    auto config = birdWorld({450, 400});
    config.deferPlayerDamageResolution = true;
    config.fireSupport = FireSupportConfig{20, 7000.0F, 12, 115.0F};
    EnemySpawn enemy{{243, 206}, {20, 20}, 5};
    enemy.sourceEnemyId = "support-shot-target";
    config.initialEnemies = {enemy};
    GameplayWorld world{config};
    world.update({}, 0.016F);
    ASSERT_FALSE(world.fireSupportShotLastUpdate());
    ASSERT_TRUE(world.urbanWildlife().front().grounded);
    ASSERT_TRUE(world.setFireSupportOrders(FireSupportMovementOrder::Hold, FireSupportFireOrder::FreeFire));
    world.update({}, 0.016F);
    ASSERT_TRUE(world.fireSupportShotLastUpdate());
    ASSERT_FALSE(world.shotFiredLastUpdate());
    expectTakeoff(world);
}


TEST(RaidUrbanWildlifeIntegrationTest, EnemyScaresOnlyItsLocalFlockAcrossTheOutdoorMap)
{
    auto config = birdWorld({650, 220});
    config.urbanWildlifeHabitats.push_back({80012, {1700, 950}, false, 0, 1});
    config.initialEnemies = {{{1700, 965}, {20, 20}, 5}};
    GameplayWorld world{config};
    world.update({}, 0.016F);
    const auto birds = world.urbanWildlife();
    ASSERT_EQ(birds.size(), 3U);
    EXPECT_EQ(birds[0].flockId, birds[1].flockId);
    EXPECT_TRUE(birds[0].grounded);
    EXPECT_TRUE(birds[1].grounded);
    EXPECT_NE(birds[0].flockId, birds[2].flockId);
    EXPECT_EQ(birds[2].state, RaidUrbanBirdState::Takeoff);
}
