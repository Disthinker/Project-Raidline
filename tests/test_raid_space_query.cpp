#include <gtest/gtest.h>

#include <cmath>
#include <utility>
#include <vector>

#include "raid_space_query.h"
#include "hospital_content_candidate.h"
#include "raid_space_signage.h"

namespace
{
    constexpr float kTolerance{0.001F};

    bool pointInside(const Vec2 point, const Rect &rect)
    {
        return point.x > rect.position.x &&
               point.x < rect.position.x + rect.size.x &&
               point.y > rect.position.y &&
               point.y < rect.position.y + rect.size.y;
    }
}

// Check the entire dense field against an exhaustive scan of the input
// rectangles. No spatial index or projection of rectangles onto grid ranges.
struct RaidSpaceNavigationFieldTestAccess
{
    static void compare(Vec2 actor, Vec2 size, float clearance,
                        const std::vector<BallisticBlocker> &walls)
    {
        const auto field = RaidSpaceNavigationField::build(actor, size, walls, clearance);
        ASSERT_TRUE(field);
        ASSERT_TRUE(field->usesDenseGrid_);
        const auto columns = static_cast<std::size_t>(std::floor((size.x - actor.x) / 48.F)) + 1;
        const auto rows = static_cast<std::size_t>(std::floor((size.y - actor.y) / 48.F)) + 1;
        ASSERT_EQ(field->denseGridColumns_, columns);
        ASSERT_EQ(field->denseGridRows_, rows);
        ASSERT_EQ(field->portalChunkSizeCells_, 16U);
        ASSERT_EQ(field->portalChunkColumns_, (columns + 15) / 16);
        ASSERT_EQ(field->portalChunkRows_, (rows + 15) / 16);
        const auto at = [&](std::size_t i) {
            return Vec2{actor.x * .5F + float(i % columns) * 48.F,
                        actor.y * .5F + float(i / columns) * 48.F};
        };
        auto expanded = walls;
        const float dx = actor.x * .5F + clearance, dy = actor.y * .5F + clearance;
        for (auto &wall : expanded) {
            wall.bounds.position.x -= dx;
            wall.bounds.position.y -= dy;
            wall.bounds.size.x += 2.F * dx;
            wall.bounds.size.y += 2.F * dy;
        }
        std::vector<std::uint8_t> cells(columns * rows, 1), links(cells.size());
        std::vector<std::uint8_t> portals(((columns + 15) / 16) * ((rows + 15) / 16));
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const auto p = at(i);
            for (const auto &wall : expanded) {
                const auto &r = wall.bounds;
                if (p.x > r.position.x + .001F && p.x < r.position.x + r.size.x - .001F &&
                    p.y > r.position.y + .001F && p.y < r.position.y + r.size.y - .001F) {
                    cells[i] = 0;
                    break;
                }
            }
        }
        const auto chunk = [&](std::size_t i) {
            return (i / columns / 16) * ((columns + 15) / 16) + (i % columns) / 16;
        };
        const auto connect = [&](std::size_t i, std::size_t j, std::uint8_t bit) {
            if (!cells[i] || !cells[j] || !raidSpaceHasLineOfSight(at(i), at(j), expanded))
                return;
            links[i] |= bit;
            if (chunk(i) != chunk(j)) portals[chunk(i)] |= bit;
        };
        for (std::size_t i = 0; i < cells.size(); ++i) {
            if (i >= columns) connect(i, i - columns, 1);
            if (i % columns) connect(i, i - 1, 2);
            if (i % columns + 1 < columns) connect(i, i + 1, 4);
            if (i + columns < cells.size()) connect(i, i + columns, 8);
        }
        EXPECT_EQ(field->denseGridWalkable_, cells);
        EXPECT_EQ(field->denseGridConnections_, links);
        EXPECT_EQ(field->portalChunkConnections_, portals);
    }
};

TEST(RaidSpaceQueryTest, DenseGridMatchesExhaustiveScanAtOpenFacesAndThinChunkSeams)
{
    for (const float offset : {-.002F, -.001F, 0.F, .001F, .002F}) {
        SCOPED_TRACE(offset);
        const Vec2 actor{10.5F, 13.25F};
        // At x=96 the right face expands exactly to the third column.
        std::vector<BallisticBlocker> walls{
            {1, {{64.F, 55.F}, {32.F + offset, 164.5F}}},
            {2, {{202.5F + offset, 40.F}, {1.F, 60.F}}},
            {3, {{749.75F, -40.F}, {.125F, 980.F}}},
            {4, {{-40.F, 750.25F}, {980.F, .25F}}},
            {5, {{30.F, 30.F}, {34.5F, 64.F}}},
            {6, {{-50.F, -30.F}, {54.5F, 34.25F}}},
        };
        // Enter the dense path at exactly 48 obstacles, with overlaps and
        // off-map geometry that must not affect the rightmost column.
        for (unsigned i = 6; i < 48; ++i)
            walls.push_back({i + 1, {{950.F + float(i), 145.F}, {3.F, 900.F}}});
        RaidSpaceNavigationFieldTestAccess::compare(actor, {829.75F, 849.5F}, 0.F, walls);
        walls.push_back({49, {{300.F, 405.F}, {257.25F, 35.5F}}});
        RaidSpaceNavigationFieldTestAccess::compare(actor, {829.75F, 849.5F}, 2.125F, walls);
    }
}

TEST(RaidSpaceQueryTest, DenseGridMatchesExhaustiveScanWithOneCellAndPartialLastCells)
{
    const Vec2 actor{20.25F, 9.75F};
    std::vector<BallisticBlocker> walls;
    for (unsigned i = 0; i < 65; ++i) {
        walls.push_back({i + 1, {{float(i % 9) * 63.75F + 26.F, float(i % 7) * 87.F + 16.F},
                                 {.25F, .125F}}});
    }
    for (const auto size : {actor, Vec2{68.249F, 560.F}, Vec2{68.25F, 57.75F},
                            Vec2{600.25F, 9.75F}, Vec2{525.125F, 560.75F}}) {
        SCOPED_TRACE(size.x);
        RaidSpaceNavigationFieldTestAccess::compare(actor, size, 2.25F, walls);
    }
    EXPECT_FALSE(RaidSpaceNavigationField::build(actor, {20.F, 10.F}, walls));
}

TEST(RaidSpaceQueryTest, LineOfSightUsesPublishedBlockerInterior)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{90.0F, 40.0F}, Vec2{20.0F, 80.0F}}}};

    EXPECT_FALSE(raidSpaceHasLineOfSight(
        Vec2{40.0F, 80.0F},
        Vec2{160.0F, 80.0F},
        blockers));
    EXPECT_TRUE(raidSpaceHasLineOfSight(
        Vec2{40.0F, 20.0F},
        Vec2{160.0F, 20.0F},
        blockers));
    EXPECT_TRUE(raidSpaceHasLineOfSight(
        Vec2{40.0F, 40.0F},
        Vec2{160.0F, 40.0F},
        blockers));
}

TEST(RaidSpaceQueryTest, HospitalInteriorConnectsExitRoomsLootAndEnemies)
{
    const auto content = hospitalContentCandidate();
    const auto &interior = content.map(MapDefinitionId{"map.raid.hospital_district"}).interiors.front();
    std::vector<BallisticBlocker> blockers;
    for (const auto &definition : interior.ballisticBlockers)
        blockers.push_back({static_cast<std::uint64_t>(blockers.size() + 1U),
            {definition.bounds.position, definition.bounds.size}});
    const auto field = RaidSpaceNavigationField::build({50, 50}, interior.worldSize, blockers);
    ASSERT_TRUE(field.has_value());
    for (const auto &slot : interior.lootSlots)
    {
        SCOPED_TRACE(slot.id);
        EXPECT_TRUE(field->nextWaypoint(interior.interiorSpawn, slot.position, 0.0F).has_value());
    }
    for (const auto &enemy : interior.enemies)
        EXPECT_TRUE(field->nextWaypoint(enemy.position, interior.interiorSpawn, 0.0F).has_value());
}

TEST(RaidSpaceQueryTest, HospitalSignsStayInTheirOwnSpaceAndCamera)
{
    const auto &map = publishedContentRegistry().map(MapDefinitionId{"map.raid.hospital_district"});
    const auto &interior = map.interiors.front();
    const auto signs = raidRoomSigns(map, interior.id, interior.worldSize);
    ASSERT_EQ(signs.size(), 6U);
    EXPECT_TRUE(raidRoomSigns(map, outdoorRaidSpaceId(), interior.worldSize).empty());
    EXPECT_TRUE(raidRoomSigns(map, interior.id, {12800,7200}).empty());
    for (const auto &sign : signs)
    {
        EXPECT_TRUE(raidSignVisible(sign.bounds, {{0,0},interior.worldSize}));
        EXPECT_FALSE(raidSignVisible(sign.bounds, {{5000,5000},{1280,720}}));
        for (const auto &blocker : interior.ballisticBlockers)
            EXPECT_FALSE(raidSignVisible(sign.bounds, blocker.bounds));
    }
    RaidLandmarkPlacementSnapshot landmark;
    landmark.displayName = "DISTRICT HOSPITAL";
    landmark.structures = {{{100,100},{300,200}}};
    RaidOutdoorPropSnapshot prop;
    prop.bounds = landmark.structures.front();
    EXPECT_EQ(raidLandmarkStructureSign(prop, {&landmark,1}), "DISTRICT HOSPITAL");
    prop.bounds.position.x += 1;
    EXPECT_TRUE(raidLandmarkStructureSign(prop, {&landmark,1}).empty());
}

TEST(RaidSpaceQueryTest, ClearRouteReturnsGoal)
{
    const std::vector<BallisticBlocker> blockers;
    const Vec2 goal{300.0F, 200.0F};

    const std::optional<Vec2> waypoint = nextRaidSpaceWaypoint(
        RaidSpaceNavigationQuery{
            Vec2{60.0F, 60.0F},
            goal,
            Vec2{40.0F, 40.0F},
            Vec2{400.0F, 300.0F},
            blockers});

    ASSERT_TRUE(waypoint.has_value());
    EXPECT_FLOAT_EQ(waypoint->x, goal.x);
    EXPECT_FLOAT_EQ(waypoint->y, goal.y);
}

TEST(RaidSpaceQueryTest, SingleWallReturnsStableCornerWaypoint)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{150.0F, 70.0F}, Vec2{40.0F, 160.0F}}}};
    const RaidSpaceNavigationQuery query{
        Vec2{80.0F, 150.0F},
        Vec2{280.0F, 150.0F},
        Vec2{40.0F, 40.0F},
        Vec2{360.0F, 300.0F},
        blockers};

    const std::optional<Vec2> first = nextRaidSpaceWaypoint(query);
    const std::optional<Vec2> second = nextRaidSpaceWaypoint(query);

    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_NEAR(first->x, second->x, kTolerance);
    EXPECT_NEAR(first->y, second->y, kTolerance);
    EXPECT_LT(first->x, 150.0F);
    EXPECT_TRUE(first->y < 70.0F || first->y > 230.0F);
}

TEST(RaidSpaceQueryTest, MultipleWallsProduceReachableFirstStep)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{130.0F, 70.0F}, Vec2{40.0F, 150.0F}}},
        BallisticBlocker{
            2U,
            Rect{Vec2{220.0F, 110.0F}, Vec2{40.0F, 150.0F}}}};

    const std::optional<Vec2> waypoint = nextRaidSpaceWaypoint(
        RaidSpaceNavigationQuery{
            Vec2{60.0F, 150.0F},
            Vec2{330.0F, 170.0F},
            Vec2{32.0F, 32.0F},
            Vec2{400.0F, 320.0F},
            blockers});

    ASSERT_TRUE(waypoint.has_value());
    EXPECT_TRUE(raidSpaceHasLineOfSight(
        Vec2{60.0F, 150.0F},
        *waypoint,
        blockers));
    for (const BallisticBlocker &blocker : blockers)
    {
        EXPECT_FALSE(pointInside(*waypoint, blocker.bounds));
    }
}

TEST(RaidSpaceQueryTest, SealedGoalFailsClosed)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{1U, Rect{Vec2{140.0F, 80.0F}, Vec2{20.0F, 160.0F}}},
        BallisticBlocker{2U, Rect{Vec2{240.0F, 80.0F}, Vec2{20.0F, 160.0F}}},
        BallisticBlocker{3U, Rect{Vec2{140.0F, 80.0F}, Vec2{120.0F, 20.0F}}},
        BallisticBlocker{4U, Rect{Vec2{140.0F, 220.0F}, Vec2{120.0F, 20.0F}}}};

    EXPECT_FALSE(nextRaidSpaceWaypoint(
        RaidSpaceNavigationQuery{
            Vec2{60.0F, 160.0F},
            Vec2{200.0F, 160.0F},
            Vec2{32.0F, 32.0F},
            Vec2{360.0F, 320.0F},
            blockers}).has_value());
}

TEST(RaidSpaceQueryTest, GoalToleranceRoutesToTargetFlushAgainstCover)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{310.0F, 150.0F}, Vec2{20.0F, 200.0F}}}};

    const std::optional<Vec2> waypoint = nextRaidSpaceWaypoint(
        RaidSpaceNavigationQuery{
            Vec2{385.0F, 266.0F},
            Vec2{294.0F, 266.0F},
            Vec2{50.0F, 50.0F},
            Vec2{800.0F, 600.0F},
            blockers,
            2.0F,
            20.0F});

    ASSERT_TRUE(waypoint.has_value());
    EXPECT_TRUE(
        waypoint->y <= 123.0F + kTolerance ||
        waypoint->y >= 377.0F - kTolerance);
    EXPECT_GT(
        std::hypot(
            waypoint->x - 385.0F,
            waypoint->y - 266.0F),
        kTolerance);
    EXPECT_FALSE(pointInside(*waypoint, blockers.front().bounds));
}

TEST(RaidSpaceQueryTest, PreparedFieldMatchesOneShotMovingQueries)
{
    const std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1,
            Rect{Vec2{300.0F, 80.0F}, Vec2{80.0F, 300.0F}}},
        BallisticBlocker{
            2,
            Rect{Vec2{620.0F, 300.0F}, Vec2{180.0F, 70.0F}}}};
    constexpr Vec2 actorSize{50.0F, 50.0F};
    constexpr Vec2 worldSize{960.0F, 640.0F};
    const std::optional<RaidSpaceNavigationField> field =
        RaidSpaceNavigationField::build(
            actorSize,
            worldSize,
            blockers,
            2.0F);
    ASSERT_TRUE(field.has_value());
    EXPECT_FLOAT_EQ(field->actorSize().x, actorSize.x);
    EXPECT_FLOAT_EQ(field->worldSize().y, worldSize.y);

    const std::vector<std::pair<Vec2, Vec2>> queries{
        {Vec2{100.0F, 120.0F}, Vec2{860.0F, 120.0F}},
        {Vec2{100.0F, 520.0F}, Vec2{860.0F, 220.0F}},
        {Vec2{520.0F, 120.0F}, Vec2{860.0F, 520.0F}}};
    for (const auto &[start, goal] : queries)
    {
        const std::optional<Vec2> prepared =
            field->nextWaypoint(start, goal, 20.0F);
        const std::optional<Vec2> oneShot = nextRaidSpaceWaypoint(
            RaidSpaceNavigationQuery{
                start,
                goal,
                actorSize,
                worldSize,
                blockers,
                2.0F,
                20.0F});
        ASSERT_EQ(prepared.has_value(), oneShot.has_value());
        if (prepared.has_value())
        {
            EXPECT_FLOAT_EQ(prepared->x, oneShot->x);
            EXPECT_FLOAT_EQ(prepared->y, oneShot->y);
        }
    }
}

TEST(RaidSpaceQueryTest, InvalidPreparedFieldFailsClosed)
{
    EXPECT_FALSE(
        RaidSpaceNavigationField::build(
            Vec2{0.0F, 50.0F},
            Vec2{960.0F, 640.0F},
            {},
            2.0F)
            .has_value());
}

TEST(RaidSpaceQueryTest, DenseStaticFieldReturnsLocalGridStepAroundCover)
{
    std::vector<BallisticBlocker> blockers;
    blockers.push_back(BallisticBlocker{
        1U,
        Rect{Vec2{780.0F, 200.0F}, Vec2{50.0F, 400.0F}}});
    for (std::uint32_t index = 1U; index < 48U; ++index)
    {
        blockers.push_back(BallisticBlocker{
            index + 1U,
            Rect{
                Vec2{
                    80.0F + static_cast<float>(index % 16U) * 90.0F,
                    index % 2U == 0U ? 40.0F : 800.0F},
                Vec2{24.0F, 24.0F}}});
    }
    const std::optional<RaidSpaceNavigationField> field =
        RaidSpaceNavigationField::build(
            Vec2{40.0F, 40.0F},
            Vec2{1600.0F, 900.0F},
            blockers,
            2.0F);
    ASSERT_TRUE(field.has_value());

    const Vec2 start{100.0F, 400.0F};
    const std::optional<Vec2> waypoint = field->nextWaypoint(
        start, Vec2{1500.0F, 400.0F}, 20.0F);

    ASSERT_TRUE(waypoint.has_value());
    const float stepDistance = std::hypot(
        waypoint->x - start.x,
        waypoint->y - start.y);
    EXPECT_GT(stepDistance, 1.0F);
    EXPECT_LT(stepDistance, 100.0F);
    EXPECT_TRUE(raidSpaceHasLineOfSight(start, *waypoint, blockers));
}

TEST(RaidSpaceQueryTest, DenseGridConnectionsDoNotCrossThinSealedWall)
{
    std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{396.0F, 0.0F}, Vec2{2.0F, 600.0F}}}};
    for (std::uint32_t index = 1U; index < 48U; ++index)
    {
        blockers.push_back(BallisticBlocker{
            index + 1U,
            Rect{
                Vec2{20.0F + static_cast<float>(index) * 14.0F, 18.0F},
                Vec2{4.0F, 4.0F}}});
    }
    const std::optional<RaidSpaceNavigationField> field =
        RaidSpaceNavigationField::build(
            Vec2{40.0F, 40.0F},
            Vec2{800.0F, 600.0F},
            blockers,
            2.0F);
    ASSERT_TRUE(field.has_value());

    EXPECT_FALSE(field->nextWaypoint(
        Vec2{100.0F, 300.0F},
        Vec2{700.0F, 300.0F},
        20.0F).has_value());
}

TEST(RaidSpaceQueryTest, DenseGridAcceptsActorNearPartialWorldEdgeCell)
{
    std::vector<BallisticBlocker> blockers{
        BallisticBlocker{
            1U,
            Rect{Vec2{590.0F, 90.0F}, Vec2{50.0F, 420.0F}}}};
    for (std::uint32_t index = 1U; index < 48U; ++index)
    {
        blockers.push_back(BallisticBlocker{
            index + 1U,
            Rect{
                Vec2{30.0F + static_cast<float>(index) * 14.0F, 20.0F},
                Vec2{4.0F, 4.0F}}});
    }
    const std::optional<RaidSpaceNavigationField> field =
        RaidSpaceNavigationField::build(
            Vec2{40.0F, 40.0F},
            Vec2{800.0F, 600.0F},
            blockers,
            2.0F);
    ASSERT_TRUE(field.has_value());

    const Vec2 start{780.0F, 300.0F};
    const std::optional<Vec2> waypoint = field->nextWaypoint(
        start, Vec2{100.0F, 300.0F}, 20.0F);

    ASSERT_TRUE(waypoint.has_value());
    EXPECT_GT(std::hypot(
                  waypoint->x - start.x,
                  waypoint->y - start.y),
              1.0F);
    EXPECT_TRUE(raidSpaceHasLineOfSight(start, *waypoint, blockers));
}

TEST(RaidSpaceQueryTest, ThrownIlluminationRequiresBothRaysToTheSamePoint)
{
    const auto space = outdoorRaidSpaceId();
    const Vec2 observer{100, 100}, source{550, 130}, target{710, 100};
    const Rect bounds{{700, 90}, {20, 20}};
    const BallisticBlocker playerWall{1U, {{380, 80}, {10, 40}}};
    const BallisticBlocker lightWall{2U, {{620, 110}, {6, 13}}};
    for (const auto *blocker : {static_cast<const BallisticBlocker *>(nullptr),
                                &playerWall, &lightWall})
    {
        const auto index = RaidSpaceBlockerIndex::build({1500, 1000},
            blocker ? std::span<const BallisticBlocker>{blocker, 1}
                    : std::span<const BallisticBlocker>{});
        ASSERT_TRUE(index);
        std::shared_ptr<const RaidIlluminationCoverage> cache;
        RaidObservationKey key{space, observer, {1, 0}, 60, 500,
            RaidLightEnvironment::WeakIndoor, 1};
        auto view = buildRaidSpaceConeVisibility(*index, key);
        ASSERT_TRUE(view.validGeometry());
        EXPECT_FALSE(view.pointVisible(target));
        key.illumination.source = getRaidIlluminationCoverage(cache, *index, space, 1,
            "test-illumination", source, 300);
        addRaidIlluminatedObservation(view, *index, key);
        ASSERT_TRUE(view.matches(key));
        EXPECT_EQ(view.pointVisible(target), blocker == nullptr);
        EXPECT_EQ(view.boundsVisible(bounds), blocker == nullptr);
        EXPECT_EQ(RaidVisibilityBoundsQuery{view}.boundsVisible(bounds), blocker == nullptr);
        EXPECT_FALSE(view.pointVisible({475, 370})); // Lit outside the original aim angle.
    }
}

TEST(RaidSpaceQueryTest, ThrownIlluminationPreservesScopeCapAndRejectsStaleProofs)
{
    const auto space = outdoorRaidSpaceId();
    const auto index = RaidSpaceBlockerIndex::build({1600, 1000}, {});
    ASSERT_TRUE(index);
    const Vec2 observer{100, 100}, source{960, 100}, inRange{1080, 100};
    std::shared_ptr<const RaidIlluminationCoverage> cache;
    RaidObservationKey key{space, observer, {1, 0}, 100, 500,
        RaidLightEnvironment::NightOutdoor, 1};
    key.illumination.source = getRaidIlluminationCoverage(cache, *index, space, 1,
        "test-illumination", source, 300);
    auto view = buildRaidSpaceConeVisibility(*index, key);
    addRaidIlluminatedObservation(view, *index, key);
    EXPECT_TRUE(view.pointVisible(inRange));
    EXPECT_FALSE(view.pointVisible({1101, 100}));
    EXPECT_EQ(key.illumination.source, getRaidIlluminationCoverage(cache, *index, space, 1,
        "test-illumination", source, 300));

    auto scoped = key;
    scoped.illumination.lensCenter = {1050, 100};
    scoped.illumination.lensRadius = 20;
    EXPECT_FALSE(view.matches(scoped));
    auto scopedView = buildRaidSpaceConeVisibility(*index, scoped);
    addRaidIlluminatedObservation(scopedView, *index, scoped);
    ASSERT_TRUE(scopedView.matches(scoped));
    EXPECT_FALSE(scopedView.pointVisible(inRange));
    EXPECT_TRUE(scopedView.pointVisible({1050, 100}));
    scoped.illumination = {};
    EXPECT_FALSE(view.matches(scoped));

    auto changedGeometry = key;
    changedGeometry.geometryRevision = 2;
    changedGeometry.illumination.source = getRaidIlluminationCoverage(cache, *index,
        space, 2, "test-illumination", source, 300);
    EXPECT_NE(changedGeometry.illumination.source, key.illumination.source);
    EXPECT_FALSE(view.matches(changedGeometry));
}
