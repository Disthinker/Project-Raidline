#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <cmath>

#include "raid_urban_wildlife_habitat.h"

namespace
{
constexpr ContentRect kWalkable{{0.0F, 0.0F}, {4096.0F, 3072.0F}};
constexpr Vec2 kSpawn{256.0F, 256.0F};
constexpr ContentRect kExtraction{{3600.0F, 2500.0F}, {120.0F, 120.0F}};
constexpr std::uint32_t kColumns = 64;
constexpr std::uint32_t kRows = 48;

RaidGeneratedMapLayout roadsideLayout()
{
    RaidGeneratedMapLayout layout;
    layout.layoutVersion = 1;
    layout.layoutHash = 0x123456789abcdef0ULL;
    for (std::uint16_t column = 12; column <= 28; ++column)
    {
        layout.roadCells.push_back(
            {column, 18, RaidOutdoorRoadKind::Secondary});
    }
    return layout;
}
} // namespace

TEST(RaidUrbanWildlifeHabitatTest, EmptyRoadLayoutSafelyOmitsHabitat)
{
    const RaidGeneratedMapLayout layout;
    EXPECT_TRUE(chooseRaidUrbanWildlifeHabitats(
        91, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows).empty());
}

TEST(RaidUrbanWildlifeHabitatTest, SameSeedAndFrozenLayoutSelectSameHabitat)
{
    const auto layout = roadsideLayout();
    const auto original = layout;
    const auto first = chooseRaidUrbanWildlifeHabitats(
        910223, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows);
    const auto second = chooseRaidUrbanWildlifeHabitats(
        910223, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows);

    ASSERT_FALSE(first.empty());
    ASSERT_FALSE(second.empty());
    ASSERT_EQ(first.size(), second.size());
    for (std::size_t i = 0; i < first.size(); ++i)
    {
        EXPECT_EQ(first[i].instanceId, second[i].instanceId);
        EXPECT_FLOAT_EQ(first[i].groundCenter.x, second[i].groundCenter.x);
        EXPECT_FLOAT_EQ(first[i].groundCenter.y, second[i].groundCenter.y);
        EXPECT_EQ(first[i].crowCount, second[i].crowCount);
        EXPECT_EQ(first[i].sparrowCount, second[i].sparrowCount);
    }
    EXPECT_FLOAT_EQ(first.front().groundCenter.x, second.front().groundCenter.x);
    EXPECT_FLOAT_EQ(first.front().groundCenter.y, second.front().groundCenter.y);
    EXPECT_EQ(first.front().initialFacingRight, second.front().initialFacingRight);
    EXPECT_EQ(first.front().crowCount, second.front().crowCount);
    EXPECT_EQ(first.front().sparrowCount, second.front().sparrowCount);
    EXPECT_NE(first.front().instanceId, 0U);
    EXPECT_GE(first.front().crowCount + first.front().sparrowCount, 1);
    EXPECT_LE(first.front().crowCount + first.front().sparrowCount, 2);
    EXPECT_EQ(layout, original);
}

TEST(RaidUrbanWildlifeHabitatTest, ReservedMapFactsAreAvoided)
{
    auto layout = roadsideLayout();
    const auto baseline = chooseRaidUrbanWildlifeHabitats(
        910224, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows);
    ASSERT_FALSE(baseline.empty());

    layout.resourcePoints.push_back({
        "resource.blocked", "resource.test", "blocked",
        RaidResourcePointKind::Ordinary, LootTableDefinitionId{"loot.test"},
        1, 1,
        {{baseline.front().groundCenter.x - 128.0F,
          baseline.front().groundCenter.y - 128.0F},
         {256.0F, 256.0F}},
        0, {}});
    const auto moved = chooseRaidUrbanWildlifeHabitats(
        910224, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows);

    ASSERT_FALSE(moved.empty());
    EXPECT_TRUE(moved.front().groundCenter.x != baseline.front().groundCenter.x ||
                moved.front().groundCenter.y != baseline.front().groundCenter.y);
}

TEST(RaidUrbanWildlifeHabitatTest, FullyBlockedRoadsideSafelyOmitsHabitat)
{
    auto layout = roadsideLayout();
    layout.ballisticBlockers.push_back(kWalkable);

    EXPECT_TRUE(chooseRaidUrbanWildlifeHabitats(
        910223, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows).empty());
}

TEST(RaidUrbanWildlifeHabitatTest, FeedingSiteStaysInsideWalkableBounds)
{
    const auto layout = roadsideLayout();
    const auto habitat = chooseRaidUrbanWildlifeHabitats(
        0xfeedbeefU, kWalkable, kSpawn, kExtraction, layout, kColumns, kRows);

    ASSERT_FALSE(habitat.empty());
    const auto inside = [](Vec2 point)
    {
        return point.x >= kWalkable.position.x &&
            point.y >= kWalkable.position.y &&
            point.x <= kWalkable.position.x + kWalkable.size.x &&
            point.y <= kWalkable.position.y + kWalkable.size.y;
    };
    EXPECT_TRUE(inside(habitat.front().groundCenter));
}

TEST(RaidUrbanWildlifeHabitatTest, UsesPublishedMapGridScaleInsteadOfAssuming64Pixels)
{
    constexpr ContentRect world{{0.0F, 0.0F}, {25600.0F, 14400.0F}};
    constexpr ContentRect extraction{{24800.0F, 13600.0F}, {120.0F, 120.0F}};
    const auto layout = roadsideLayout();
    const auto habitat = chooseRaidUrbanWildlifeHabitats(
        0x9001U, world, {160.0F, 160.0F}, extraction, layout, 320U, 180U);

    ASSERT_FALSE(habitat.empty());
    EXPECT_NEAR(std::fmod(habitat.front().groundCenter.x, 80.0F), 40.0F, 0.001F);
    EXPECT_NEAR(std::fmod(habitat.front().groundCenter.y, 80.0F), 40.0F, 0.001F);
}


TEST(RaidUrbanWildlifeHabitatTest, FullFrontierScaleHasSpacedSmallFlocksAcrossDistricts)
{
    constexpr ContentRect world{{0,0},{25600,14400}};
    constexpr Vec2 spawn{320,320};
    constexpr ContentRect extract{{23000,12000},{160,160}};
    const std::array<Vec2, 2> threats{{{1400,1400}, {5000,4600}}};
    auto layout = roadsideLayout();
    layout.landmarks.push_back({"example", "Landmark", {{8200,6800},{880,720}},
                                0, {}, {{8400,7560}}});
    layout.roadCells.clear();
    for (std::uint16_t y = 10; y < 180; y += 20)
        for (std::uint16_t x = 0; x < 320; ++x)
            layout.roadCells.push_back({x,y,RaidOutdoorRoadKind::Secondary});

    // No navigation road cells at y=40*64. The actual 512-wide art segment
    // still excludes ground birds, including its paved end caps.
    layout.roadNetwork.push_back({4,40,394,40,RaidOutdoorRoadKind::Primary});
    for (const std::uint64_t seed : {4430206199210330501ULL, 11560031984868847711ULL, 7ULL, 803ULL})
    {
        const auto sites = chooseRaidUrbanWildlifeHabitats(seed, world, spawn, extract, layout, 320, 180, threats);
        ASSERT_GE(sites.size(), 24U);
        ASSERT_LE(sites.size(), 32U);
        std::set<std::uint64_t> ids;
        std::set<int> occupied;
        unsigned singles{}, pairs{}, artShoulders{};
        for (const auto &site : sites)
        {
            EXPECT_TRUE(ids.insert(site.instanceId).second);
            const auto at = site.groundCenter;
            const bool overlapsPavement = at.x + 48 > 0 && at.x - 48 < 398 * 64 &&
                at.y + 32 > 36 * 64 && at.y - 32 < 44 * 64;
            EXPECT_FALSE(overlapsPavement);
            // The nearest unpaved centers are only 24 px from the art
            // edge. Ground birds need 32 px here, so the actual available
            // road shoulder is one more nav cell away, at 104 px.
            if ((at.y == 2200 || at.y == 2920) && at.x < 394 * 64)
                ++artShoulders;
            const int x = static_cast<int>(at.x / world.size.x * 6);
            const int y = static_cast<int>(at.y / world.size.y * 4);
            occupied.insert(6 * y + x);
            const auto count = site.crowCount + site.sparrowCount;
            EXPECT_TRUE(count == 1 || count == 2);
            singles += count == 1;
            pairs += count == 2;
            for (const auto &other : sites)
                if (site.instanceId != other.instanceId)
                    EXPECT_GE(std::hypot(at.x - other.groundCenter.x, at.y - other.groundCenter.y), 1000);
            for (Vec2 threat : threats)
                EXPECT_GE(std::hypot(at.x - threat.x, at.y - threat.y), 650);
        }
        EXPECT_GE(occupied.size(), 16U);
        EXPECT_GE(artShoulders, 1U);
        EXPECT_LE(std::abs(static_cast<int>(singles) - static_cast<int>(pairs)), 1);
    }
}

TEST(RaidUrbanWildlifeHabitatTest, BothOrdinaryApproachesReachTheirOwnDestinationAndPassMultipleHabitats)
{
    constexpr ContentRect world{{0,0},{25600,14400}};
    constexpr Vec2 spawn{420,420};
    constexpr ContentRect extract{{20500,5500},{160,160}};
    auto layout = roadsideLayout();
    layout.landmarks.push_back({"example", "Landmark", {{8200,8800},{880,720}},
                               0, {}, {{8400,9560}}});
    layout.ballisticBlockers.push_back({{3600,0},{240,4400}});
    const auto sites = chooseRaidUrbanWildlifeHabitats(185, world, spawn, extract, layout, 320, 180);
    const auto paths = raidWildlifeApproachRoutes(world,spawn,extract,layout,320,180);
    for (const auto *path : {&paths.landmark, &paths.extraction})
    {
        ASSERT_FALSE(path->empty());
        EXPECT_LT(std::hypot(path->front().x - spawn.x, path->front().y - spawn.y), 80);
        const auto target = path == &paths.landmark ? Vec2{8400,9560} : Vec2{20580,5580};
        EXPECT_LT(std::hypot(path->back().x - target.x, path->back().y - target.y), 80);
        float distance{};
        std::set<std::uint64_t> encounters;
        for (std::size_t step = 1; step < path->size(); ++step)
        {
            const auto a = (*path)[step - 1], b = (*path)[step];
            distance += std::hypot(b.x - a.x, b.y - a.y);
            if (distance > 7000) break;
            for (const auto &site : sites)
                if (std::hypot(b.x - site.groundCenter.x, b.y - site.groundCenter.y) <= 310)
                    encounters.insert(site.instanceId);
        }
        EXPECT_GE(encounters.size(), 3U);
    }
}
