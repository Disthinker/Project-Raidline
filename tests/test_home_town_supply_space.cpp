#include <gtest/gtest.h>

#include "alpha_content_ids.h"
#include "content_registry.h"
#include "base_world.h"
#include "home_town_spatial.h"
#include "collision.h"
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

TEST_F(HomeTownSupplySpaceTest, RoomTransitionDropsOnlyTheOldSwingPresentation)
{
    world.configureMelee(publishedContentRegistry().item(alpha_content::utilityKnife).meleeUse, true, 17);
    BaseInput attack;
    attack.meleeJustPressed = true;
    static_cast<void>(world.update(attack, 1.F / 60.F));
    ASSERT_TRUE(world.commitPreparedMelee());
    const auto recovery = world.melee().recoverySeconds();
    ASSERT_GT(recovery, 0.F);
    const auto visible = world.melee().swingSeconds();
    ASSERT_GT(visible, 0.F);
    ASSERT_FALSE(world.setTownRoom(shop.id, {-1.F, -1.F}));
    EXPECT_FLOAT_EQ(world.melee().swingSeconds(), visible);
    ASSERT_TRUE(world.setTownRoom({}, shop.doors.front().outdoorPoint));
    EXPECT_FLOAT_EQ(world.melee().swingSeconds(), 0.F);
    EXPECT_FLOAT_EQ(world.melee().recoverySeconds(), recovery);
}

TEST(TownSceneContract, EveryRoomDeclaresItsCapabilitiesAndWallSafety) {
    EXPECT_EQ(homeTownRooms().size(),std::size(townScenes));
    for (const auto &scene:townScenes) {
        SCOPED_TRACE(scene.id);
        const auto *room=findHomeTownRoom(scene.id);
        ASSERT_TRUE(room);
        EXPECT_EQ(std::ranges::count(townScenes,scene.id,&TownScene::id),1);
        EXPECT_NE(scene.search,TownSearch::Unspecified);
        EXPECT_FALSE(townGroundReachable(scene.id,room->doors.front().insidePoint,{-1,-1},true));
        auto reversed=*room;
        std::reverse(reversed.walls.begin(),reversed.walls.end());
        std::size_t props=0;
        for (std::size_t i=0;i<room->walls.size();++i) {
            const auto j=room->walls.size()-1-i;
            const auto kind=townOcclusion(*room,i);
            EXPECT_EQ(kind,townOcclusion(reversed,j));
            const auto a=townFootprint(*room,i), b=townFootprint(reversed,j);
            EXPECT_EQ(a.position.x,b.position.x);
            EXPECT_EQ(a.position.y,b.position.y);
            EXPECT_EQ(a.size.x,b.size.x);
            EXPECT_EQ(a.size.y,b.size.y);
            if(kind!=TownOcclusion::Solid) { ++props;continue; }
            const auto &wall=room->walls[i];
            const Vec2 mid{wall.position.x+wall.size.x/2,wall.position.y+wall.size.y/2};
            EXPECT_FALSE(townGroundReachable(scene.id,room->doors.front().insidePoint,mid,true));
        }
        EXPECT_EQ(props>0,furnishedTownRoom(scene.id));
        EXPECT_EQ(props,room->furniture.size());
        for(const auto &p:room->furniture) {
            EXPECT_EQ(std::ranges::count(room->furniture,p.key,&TownFixture::key),1);
            const auto n=townFurnitureIndex(*room,p.key);
            ASSERT_LT(n,room->walls.size());
            EXPECT_EQ(townFurnitureIndex(reversed,p.key),room->walls.size()-1-n);
        }
        for(const auto &p:townPartitions(scene.id)) {
            Vec2 inner{float(p.left+30),float(p.back-4)};
            EXPECT_FALSE(townRoomVisible(scene.id,room->doors.front().insidePoint,inner));
            EXPECT_TRUE(townRoomVisible(scene.id,inner,inner));
        }
    }
    EXPECT_FALSE(townGroundReachable("unknown",{100,100},{110,110},true));
    EXPECT_EQ(sceneWindSpeed(true),0.F);
    EXPECT_EQ(sceneWindSpeed(false),15.F);
}

TEST_F(HomeTownSupplySpaceTest, BothIslandsCanBeCircledAndAllHallCountersReachedWithTheDoorLocked)
{
    ASSERT_EQ(shop.doors.size(),1U);
    EXPECT_EQ(shop.doors.front().outdoorPoint.x,2785);
    EXPECT_EQ(shop.doors.front().outdoorPoint.y,4438);
    EXPECT_EQ(world.worldSize().x,668);
    EXPECT_EQ(world.worldSize().y,546);
    EXPECT_EQ(world.nearbyTownDoor(),&shop.doors.front());
    walk({370,470});
    walk({110,470});
    walk({110,331});
    walk({182,331}); // Reach the original cooler target without standing in the island.
    EXPECT_TRUE(townSupplyReachable(bodyCenter(world),2,false));
    walk({208,331});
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
    walk({292,331});
    walk({208,331});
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
    EXPECT_FLOAT_EQ(repaired.x,290.F);
    EXPECT_FLOAT_EQ(repaired.y,417.F); // nearest valid point below the shelf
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

TEST_F(HomeTownSupplySpaceTest, FourShoeStopsAtActualIslandAndSlidingRestoresWithoutSnapping)
{
    // First island art x=146..182, bottom=440. Leave one native pixel
    // for a grazing shoe. Rear edge is the projected top plus the end face.
    const auto stop=[&](Vec2 from,Vec2 delta,Vec2 expected) {
        ASSERT_TRUE(world.setTownRoom("food",from));
        BaseInput move;
        move.moveLeft=delta.x<0; move.moveRight=delta.x>0;
        move.moveUp=delta.y<0; move.moveDown=delta.y>0;
        static_cast<void>(world.update(move,.45F));
        const auto at=bodyCenter(world);
        EXPECT_FLOAT_EQ(at.x,expected.x);
        EXPECT_FLOAT_EQ(at.y,expected.y);
        ASSERT_TRUE(world.setTownRoom("food",at));
        EXPECT_FLOAT_EQ(bodyCenter(world).x,at.x);
        EXPECT_FLOAT_EQ(bodyCenter(world).y,at.y);
    };
    stop({164,460},{0,-1},{164,417});
    stop({164,312},{0,1},{164,331});
    stop({286,310},{0,1},{286,331});
    stop({286,460},{0,-1},{286,417});
    stop({220,385},{1,0},{260,385});
    stop({350,385},{-1,0},{312,385});
    stop({224,385},{-1,0},{190,385});
    stop({106,385},{1,0},{138,385});
    BaseInput slide;
    slide.moveDown=slide.moveRight=true;
    static_cast<void>(world.update(slide,.05F));
    EXPECT_FLOAT_EQ(bodyCenter(world).x,138.F);
    EXPECT_GT(bodyCenter(world).y,390.F);
    walk({138,470});
    walk({138,350});
    EXPECT_FALSE(townSupplyPositionValid({139,392},false));
    EXPECT_TRUE(townSupplyPositionValid({164,418},false));
    EXPECT_FALSE(townSupplyPositionValid({164,416},false));
}

TEST_F(HomeTownSupplySpaceTest, ProjectedIslandRearStopsShortStepsAndSlidesAcrossBoth)
{
    for (const float x:{164.F,286.F}) {
        ASSERT_TRUE(world.setTownRoom("food",{x,330}));
        BaseInput step;
        step.moveDown=true;
        for (int i=0;i<12;++i) {
            static_cast<void>(world.update(step,1.F/120.F));
            ASSERT_EQ(bodyCenter(world).y,331.F);
        }
        EXPECT_FALSE(townSupplyPositionValid({x,331.25F},false));
        EXPECT_FALSE(world.setTownRoom("food",{x,353}));
        step.moveRight=true;
        step.sprint=true;
        static_cast<void>(world.update(step,1.F/60.F));
        EXPECT_GT(bodyCenter(world).x,x);
        EXPECT_EQ(bodyCenter(world).y,331.F);
    }
    ASSERT_TRUE(world.setTownRoom("food",{110,331}));
    walk({388,331});
    walk({110,331});
    RecordProperty("rearWorld",364);
    RecordProperty("stopCenter",int(bodyCenter(world).y));
}

TEST_F(HomeTownSupplySpaceTest, SeparateTableAndChairFeetLeaveARealAisle)
{
    ASSERT_TRUE(world.setTownRoom("house",{110,399}));
    // Desk ends at 420, rolling chair begins at 454. The avatar's upper
    // body overlaps the drawing while both shoes pass between the two.
    walk({200,399});
    walk({110,399});
    walk({146,399});
    for (bool towardDesk:{true,false}) {
        BaseInput move;
        move.moveUp=towardDesk;
        move.moveDown=!towardDesk;
        static_cast<void>(world.update(move,.3F));
        EXPECT_FLOAT_EQ(bodyCenter(world).y,towardDesk ? 397.F : 421.F);
    }
    for (const auto &room:homeTownRooms()) {
        for(std::size_t i=0;i<room.walls.size();++i) {
            const auto b=townFootprint(room,i);
            const auto raw=room.walls[i];
            ASSERT_GT(b.size.x,0.F);
            ASSERT_GT(b.size.y,0.F);
            EXPECT_GE(b.position.x,raw.position.x);
            // The station already supplies measured floor rectangles for every
            // piece (including each individual door sweep). A second inset
            // would erase small feet and change the two intended escape routes.
            if (room.id=="police") {
                EXPECT_EQ(b.position.x,raw.position.x);
                EXPECT_EQ(b.position.y,raw.position.y);
                EXPECT_EQ(b.size.x,raw.size.x);
                EXPECT_EQ(b.size.y,raw.size.y);
            } else if (room.id=="food" && (i==11 || i==12)) {
                EXPECT_EQ(b.position.y,364.F);
                EXPECT_EQ(b.position.y+b.size.y,440.F);
                EXPECT_EQ(b.size.x,32.F);
            } else if (room.id=="food" && (i==13 || i==14)) {
                EXPECT_EQ(b.position.y,344.F);
            } else if ((room.id=="clothes" && (i==20||i==21)) || (room.id=="tools" && (i==16||i==17))) {
                EXPECT_EQ(b.position.y,376.F);
            } else {
                EXPECT_EQ(b.position.y,raw.position.y+
                    (townOcclusion(room,i)==TownOcclusion::Solid ? 0.F : 10.F));
            }
            EXPECT_LE(b.position.x+b.size.x,raw.position.x+raw.size.x);
            EXPECT_LE(b.position.y+b.size.y,raw.position.y+raw.size.y);
            if (townOcclusion(room,i)==TownOcclusion::Solid) {
                EXPECT_EQ(b.size.x,raw.size.x);
                EXPECT_EQ(b.size.y,raw.size.y);
            }
        }
    }
}

TEST_F(HomeTownSupplySpaceTest, FourFrontagesStopAtTheDrawnFaceAndLeaveThePavingClear)
{
    for (const auto &district:world.layout().districts) {
        const auto id=district.stableId;
        if (!interactiveTownRoom(id)) continue;
        SCOPED_TRACE(id);
        const auto *room=findHomeTownRoom(id);
        ASSERT_NE(room,nullptr);
        const auto door=room->doors.front().outdoorPoint;
        EXPECT_FLOAT_EQ(door.y,district.bounds.position.y+district.bounds.size.y+58);
        EXPECT_NEAR(door.x,district.bounds.position.x+district.bounds.size.x*.5F,4.F);
        // Restore a cleared street so contact damage from the clothing-store
        // guard cannot slow the measured four-unit walking steps.
        ASSERT_TRUE(world.setTownRoom({},door,{},true));
        EXPECT_TRUE(world.townRoomEnemySnapshots().empty());
        ASSERT_EQ(world.nearbyTownDoor(),&room->doors.front());
        walk({door.x-120,door.y});
        walk({door.x+120,door.y});
        walk(door);
        BaseInput north;
        north.moveUp=true;
        for(int i=0;i<10;++i) static_cast<void>(world.update(north,.025F));
        EXPECT_NEAR(world.playerPosition().y,door.y-58,.01F);
        walk(door);
        ASSERT_TRUE(world.setTownRoom(id,room->doors.front().insidePoint));
    }
    ASSERT_TRUE(world.setTownRoom({},{2785,4438}));
    walk({2785,4680});
    ASSERT_TRUE(world.setTownRoom({},{850,4800}));
    EXPECT_EQ(bodyCenter(world).x,798);
    ASSERT_TRUE(world.setTownRoom({},{10030,4200}));
    EXPECT_EQ(bodyCenter(world).x,10172);
    ASSERT_TRUE(world.setTownRoom({},{2785,3922}));
    EXPECT_EQ(bodyCenter(world).y,3922);
    EXPECT_EQ(world.nearbyTownDoor(),nullptr);
}
