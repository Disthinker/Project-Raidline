#include <gtest/gtest.h>

#include "base_world.h"
#include "home_town_rooms.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
Vec2 bodyCenter(const BaseWorld &world)
{
    const Vec2 p = world.playerPosition(), size = world.playerSize();
    return {p.x + size.x / 2,p.y + size.y / 2};
}

class HomeTownSupplySpaceTest : public ::testing::Test
{
protected:
    BaseWorld world;
    const HomeTownRoom &shop = *findHomeTownRoom("food");

    void SetUp() override
    {
        world.configureSite(kFoundingRegion.value(),{}, "survey",kFixedHomeTownLayout);
        ASSERT_TRUE(world.setTownRoom(shop.id,shop.doors.front().insidePoint));
    }

    // Traverse each straight leg with normal player input and collision sweeps.
    void walk(Vec2 target)
    {
        const Vec2 from = bodyCenter(world);
        const float dx = target.x-from.x, dy = target.y-from.y;
        ASSERT_TRUE(std::abs(dx) < .01F || std::abs(dy) < .01F);
        BaseInput move;
        move.moveLeft = dx < -.01F;
        move.moveRight = dx > .01F;
        move.moveUp = dy < -.01F;
        move.moveDown = dy > .01F;
        for (float left = std::max(std::abs(dx),std::abs(dy)); left > .01F; left -= 4.F)
            static_cast<void>(world.update(move,std::min(4.F,left) / 240.F));
        EXPECT_NEAR(bodyCenter(world).x,target.x,.01F);
        EXPECT_NEAR(bodyCenter(world).y,target.y,.01F);
    }
};

TEST_F(HomeTownSupplySpaceTest, BothIslandsCanBeCircledAndAllHallCountersReachedWithTheDoorLocked)
{
    ASSERT_EQ(shop.doors.size(),1U);
    EXPECT_EQ(shop.doors.front().outdoorPoint.x,2785);
    EXPECT_EQ(shop.doors.front().outdoorPoint.y,3922);
    EXPECT_EQ(world.worldSize().x,668);
    EXPECT_EQ(world.worldSize().y,546);
    EXPECT_EQ(world.nearbyTownDoor(),&shop.doors.front());
    walk({370,470});
    walk({110,470});
    walk({110,344});
    walk(townSupplyPoint(2));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),2,false));
    walk({208,344});
    walk(townSupplyPoint(0));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),0,false));
    walk({242,404});
    walk(townSupplyPoint(1));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),1,false));
    walk({242,470});
    walk({405,470});
    walk(townSupplyPoint(3));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),3,false));
    EXPECT_EQ(world.nearbyTownDoor(),nullptr);
    walk({405,310});
    walk(townSupplyPoint(6));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),6,false));
    walk({292,344});
    walk({208,344});
    walk({208,470});
    walk({370,470});
    walk(shop.doors.front().insidePoint);
    EXPECT_EQ(world.nearbyTownDoor(),&shop.doors.front());
}

TEST_F(HomeTownSupplySpaceTest, OpeningReplacesOneShotBlockerWithoutRevealingOrChangingSpaces)
{
    const Vec2 approach = townSupplyPoint(6), shelf = townSupplyPoint(5);
    ASSERT_TRUE(world.setTownRoom(shop.id,approach));
    const auto key = world.observationKey();
    const auto &shots = world.shotVisualBlockers();
    const auto closed = std::ranges::find(shots,kTownSupplyDoorBlockerId,&BallisticBlocker::id);
    ASSERT_NE(closed,shots.end());
    EXPECT_EQ(closed->bounds.position.x,townSupplyDoorBounds().position.x);
    EXPECT_EQ(closed->bounds.position.y,townSupplyDoorBounds().position.y);
    EXPECT_EQ(closed->bounds.size.x,townSupplyDoorBounds().size.x);
    EXPECT_EQ(closed->bounds.size.y,townSupplyDoorBounds().size.y);
    EXPECT_FALSE(world.playerEffectsGeometry().hasLineOfSight(approach,shelf));
    BaseInput forward;
    forward.moveUp = true;
    static_cast<void>(world.update(forward,1.F));
    EXPECT_FLOAT_EQ(bodyCenter(world).y,300.F);
    world.setTownSupplyDoor(true);
    EXPECT_EQ(world.activeSpaceId(),key.spaceId);
    EXPECT_EQ(world.townRoom(),&shop);
    EXPECT_FLOAT_EQ(bodyCenter(world).y,300.F);
    const auto openKey = world.observationKey();
    EXPECT_NE(openKey.geometryRevision,key.geometryRevision);
    world.setTownSupplyDoor(true);
    EXPECT_EQ(world.observationKey().geometryRevision,openKey.geometryRevision);
    EXPECT_EQ(std::ranges::find(shots,kTownSupplyDoorBlockerId,&BallisticBlocker::id),shots.end());
    EXPECT_TRUE(world.playerEffectsGeometry().hasLineOfSight(approach,shelf));
    EXPECT_FALSE(world.playerEffectsGeometry().hasLineOfSight({323,310},{323,160}));
    EXPECT_FALSE(townSupplyLineOfSight(bodyCenter(world),shelf,true));
    EXPECT_FALSE(townSupplyReachable(bodyCenter(world),6,true));
    walk({292,274});
    EXPECT_FALSE(townSupplyInStock(bodyCenter(world)));
    EXPECT_FALSE(townSupplyLineOfSight(bodyCenter(world),{292,260},true));
    walk({292,268});
    EXPECT_TRUE(townSupplyInStock(bodyCenter(world)));
    EXPECT_TRUE(townSupplyLineOfSight(bodyCenter(world),shelf,true));
    walk({292,158});
    walk(shelf);
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),5,true));
    walk({282,160});
    walk(townSupplyPoint(4));
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),4,true));
    walk({292,160});
    walk(approach);
    EXPECT_FALSE(townSupplyLineOfSight(bodyCenter(world),shelf,true));
    EXPECT_EQ(world.activeSpaceId(),key.spaceId);
}

TEST_F(HomeTownSupplySpaceTest, CheckpointsOnlyRestoreOnThePermittedSideAndNeverInsideALeaf)
{
    const auto before = bodyCenter(world);
    EXPECT_FALSE(world.setTownRoom(shop.id,townSupplyPoint(4)));
    EXPECT_FALSE(world.setTownRoom(shop.id,{292,272}));
    EXPECT_FALSE(world.setTownRoom(shop.id,{160,412}));
    EXPECT_EQ(bodyCenter(world).x,before.x);
    EXPECT_EQ(bodyCenter(world).y,before.y);
    ASSERT_TRUE(world.setTownRoom({},shop.doors.front().outdoorPoint));
    const auto street = world.observationKey();
    world.setTownSupplyDoor(true);
    EXPECT_EQ(world.observationKey(),street);
    EXPECT_FALSE(world.setTownRoom(shop.id,{304,230})); // right shoulder clips open leaf
    ASSERT_TRUE(world.setTownRoom(shop.id,townSupplyPoint(4)));
    EXPECT_TRUE(townSupplyInStock(bodyCenter(world)));
    EXPECT_FALSE(townSupplyReachable(bodyCenter(world),4,false));
    EXPECT_FALSE(townSupplyReachable(bodyCenter(world),0,true));
    EXPECT_FALSE(townSupplyReachable(bodyCenter(world),-1,true));
    EXPECT_FALSE(townSupplyReachable(bodyCenter(world),7,true));
}

TEST(HomeTownSupplySpaceGeometryTest, LegacyPlayersKeepValidCoordinatesOrReturnToNearestHallFootprint)
{
    for (const Vec2 p : {Vec2{180,200},Vec2{290,412},Vec2{668,476},Vec2{207,60},Vec2{292,220}}) {
        const Vec2 safe = townSupplySafePosition(p,false);
        EXPECT_TRUE(townSupplyPositionValid(safe,false));
        EXPECT_FALSE(townSupplyInStock(safe));
        EXPECT_EQ(townSupplySafePosition(safe,false).x,safe.x);
        EXPECT_EQ(townSupplySafePosition(safe,false).y,safe.y);
    }
    const Vec2 repaired = townSupplySafePosition({290,412},false);
    EXPECT_FLOAT_EQ(repaired.x,324.F);
    EXPECT_FLOAT_EQ(repaired.y,412.F);
    const Vec2 original{360.25F,452.5F};
    EXPECT_EQ(townSupplySafePosition(original,false).x,original.x);
    EXPECT_EQ(townSupplySafePosition(original,false).y,original.y);
    EXPECT_TRUE(townSupplyInStock(townSupplySafePosition({90,120},true)));
    EXPECT_FALSE(townSupplyLineOfSight({110,400},{225,400},true));
    EXPECT_FALSE(townSupplyLineOfSight({110,400},{160,400},true));
    EXPECT_TRUE(townSupplyLineOfSight({110,340},{225,340},true));
    EXPECT_FALSE(townSupplyPositionValid({std::numeric_limits<float>::quiet_NaN(),400},true));
}
} // namespace
