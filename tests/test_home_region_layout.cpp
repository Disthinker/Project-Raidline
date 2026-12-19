#include <gtest/gtest.h>

#include <algorithm>
#include <queue>

#include "collision.h"
#include <cmath>
#include "base_world.h"
#include "home_founding_domain.h"
#include "home_region_layout.h"
#include "home_founding_types.h"

namespace
{
Rect rect(ContentRect value)
{
    return Rect{value.position, value.size};
}
}

TEST(HomeRegionLayoutTest, GenerationIsDeterministicPerBaseSite)
{
    const HomeRegionLayout first =
        generateHomeRegionLayout("regional_base_site.greyline_yard");
    const HomeRegionLayout second =
        generateHomeRegionLayout("regional_base_site.greyline_yard");
    EXPECT_EQ(first.layoutHash, second.layoutHash);
    EXPECT_EQ(first.districts, second.districts);
    EXPECT_EQ(first.terrainSpans, second.terrainSpans);
    EXPECT_EQ(first.roadCells, second.roadCells);
    EXPECT_EQ(first.props, second.props);
    EXPECT_EQ(first.layoutHash, homeRegionLayoutHash(first));
    EXPECT_NE(first.layoutHash,
              generateHomeRegionLayout(
                  "regional_base_site.ashworks_logistics_yard").layoutHash);
}

TEST(HomeRegionLayoutTest, BaseIsSmallParcelInsideLargeWorld)
{
    const HomeRegionLayout layout =
        generateHomeRegionLayout("regional_base_site.greyline_yard");
    EXPECT_FLOAT_EQ(layout.worldSize.x, 12800.0F);
    EXPECT_FLOAT_EQ(layout.worldSize.y, 7200.0F);
    EXPECT_GE(layout.baseParcel.position.x, 0.0F);
    EXPECT_GE(layout.baseParcel.position.y, 0.0F);
    EXPECT_LE(layout.baseParcel.position.x + layout.baseParcel.size.x,
              layout.worldSize.x);
    EXPECT_LE(layout.baseParcel.position.y + layout.baseParcel.size.y,
              layout.worldSize.y);
    EXPECT_LT(layout.baseParcel.size.x * layout.baseParcel.size.y,
              layout.worldSize.x * layout.worldSize.y * 0.03F);
    EXPECT_EQ(std::count_if(
                  layout.districts.begin(), layout.districts.end(),
                  [](const HomeRegionDistrictSnapshot &district)
                  { return district.kind == HomeRegionDistrictKind::Base; }),
              1);
}

TEST(HomeRegionLayoutTest, RoadsTerrainAndPropsFormEnvironmentWithoutOverlap)
{
    const HomeRegionLayout layout =
        generateHomeRegionLayout("regional_base_site.greyline_yard");
    EXPECT_GT(layout.terrainSpans.size(), 300U);
    EXPECT_GT(layout.roadCells.size(), 1000U);
    EXPECT_GT(layout.props.size(), 150U);
    EXPECT_EQ(layout.movementBlockers.size(),
              std::count_if(
                  layout.props.begin(), layout.props.end(),
                  [](const RaidOutdoorPropSnapshot &prop)
                  { return prop.collidable; }));
    for (std::size_t left{}; left < layout.props.size(); ++left)
    {
        EXPECT_FALSE(isCollision(rect(layout.props[left].bounds),
                                 rect(layout.baseParcel)));
        for (std::size_t right = left + 1U; right < layout.props.size(); ++right)
            EXPECT_FALSE(isCollision(rect(layout.props[left].bounds),
                                     rect(layout.props[right].bounds)));
    }
}

TEST(HomeRegionLayoutTest, PublishesAllRequiredEnvironmentKinds)
{
    const HomeRegionLayout layout =
        generateHomeRegionLayout("regional_base_site.greyline_yard");
    for (const RaidOutdoorPropKind kind : {
             RaidOutdoorPropKind::Factory,
             RaidOutdoorPropKind::Warehouse,
             RaidOutdoorPropKind::Container,
             RaidOutdoorPropKind::EngineeringEquipment,
             RaidOutdoorPropKind::Car,
             RaidOutdoorPropKind::Truck,
             RaidOutdoorPropKind::RoadBarrier,
             RaidOutdoorPropKind::Debris})
        EXPECT_TRUE(std::any_of(
            layout.props.begin(), layout.props.end(),
            [kind](const RaidOutdoorPropSnapshot &prop)
            { return prop.kind == kind; }));
}

TEST(HomeRegionLayoutTest, FixedTownPreservesAllNamedPlacesAndActualRoadWidths)
{
    const auto site=kFoundingRegion.value();
    const auto layout=generateFoundingHomeRegionLayout(site,"survey",kFixedHomeTownLayout);
    const auto repeat=generateFoundingHomeRegionLayout(site,"survey",kFixedHomeTownLayout);
    EXPECT_EQ(layout.layoutHash,repeat.layoutHash);
    EXPECT_EQ(layout.fixedTownArt.roadNetwork,repeat.fixedTownArt.roadNetwork);
    EXPECT_NE(layout.layoutHash,generateFoundingHomeRegionLayout(site,"survey").layoutHash);
    for (const auto id : {"food","tools","repair","electronics","pharmacy","clothes",
                          "school","clinic","house","apartments","market","factory","police","east_culvert"})
        EXPECT_EQ(std::ranges::count(layout.districts,std::string_view{id},&HomeRegionDistrictSnapshot::stableId),1)
            << id;
    ASSERT_EQ(std::ranges::count(layout.districts,HomeRegionDistrictKind::TownField,
        &HomeRegionDistrictSnapshot::kind),3);
    EXPECT_EQ(std::ranges::count(layout.districts,HomeTownRisk::High,&HomeRegionDistrictSnapshot::risk),2);
    for (const auto [kind,width] : {std::pair{RaidOutdoorRoadKind::Primary,512},
         {RaidOutdoorRoadKind::Secondary,256},{RaidOutdoorRoadKind::Access,128}}) {
        EXPECT_EQ(raidRoadHalfWidthTiles(kind)*128,width);
        EXPECT_TRUE(std::ranges::any_of(layout.fixedTownArt.roadNetwork,
            [kind](const auto &road){return road.kind==kind;}));
    }
    for (const auto &plot : homePlotDefinitions(kFixedHomeTownLayout))
        EXPECT_EQ(generateFoundingHomeRegionLayout(site,plot.id,kFixedHomeTownLayout).baseParcel,plot.bounds);
}

TEST(HomeRegionLayoutTest, FixedTownFoodApproachReachesAllPlotsWithoutHighRisk)
{
    const auto layout=generateFoundingHomeRegionLayout(kFoundingRegion.value(),"survey",kFixedHomeTownLayout);
    const auto food=std::ranges::find(layout.districts,std::string_view{"food"},&HomeRegionDistrictSnapshot::stableId);
    ASSERT_NE(food,layout.districts.end());
    constexpr int step=40;
    const int columns=static_cast<int>(layout.worldSize.x)/step;
    const int rows=static_cast<int>(layout.worldSize.y)/step;
    const auto cell=[&](Vec2 p) {
        return static_cast<int>(p.y)/step*columns+static_cast<int>(p.x)/step;
    };
    const auto start=cell({food->bounds.position.x+food->bounds.size.x*.5F,food->bounds.position.y-84.F});
    std::vector<Rect> forbidden;
    for (const auto &b : layout.movementBlockers) forbidden.push_back(rect(b));
    for (const auto &district : layout.districts)
        if (district.risk==HomeTownRisk::High) forbidden.push_back(rect(district.bounds));
    const auto open=[&](int x,int y) {
        // Body and a small margin cover the gap between two adjacent samples.
        const Rect body{{(x+.5F)*step-21.F,(y+.5F)*step-28.F},{42,56}};
        return std::ranges::none_of(forbidden,[&](Rect b){return isCollision(body,b);});
    };
    ASSERT_TRUE(open(start%columns,start/columns));
    std::queue<int> pending;
    pending.push(start);
    std::vector<bool> seen(columns*rows);
    seen[start]=true;
    while (!pending.empty()) {
        const int at=pending.front();
        pending.pop();
        for (const auto [dx,dy] : {std::pair{1,0},{-1,0},{0,1},{0,-1}}) {
            const int x=at%columns+dx, y=at/columns+dy;
            if (x<1 || x>=columns-1 || y<1 || y>=rows-1) continue;
            const int next=y*columns+x;
            if (seen[next] || !open(x,y)) continue;
            seen[next]=true;
            pending.push(next);
        }
    }
    EXPECT_TRUE(seen[cell(kHomeTownSurveyCamp.position)]);
    for (const auto &plot : homePlotDefinitions(kFixedHomeTownLayout))
        EXPECT_TRUE(seen[cell(plot.corePosition)]) << plot.id;
}

TEST(HomeRegionLayoutTest, AllFifteenInteriorsEnterFromTheirOwnPublicDoorAndExitAtSameOpening)
{
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(), {}, "survey", kFixedHomeTownLayout);
    ASSERT_EQ(homeTownRooms().size(), 15U);
    for (const auto &room : homeTownRooms()) {
        SCOPED_TRACE(room.id);
        for (const auto &door : room.doors) {
            ASSERT_TRUE(world.setTownRoom({},door.outdoorPoint));
            const auto &outside=world.playerEffectsGeometry();
            const Rect body{world.playerPosition(),world.playerSize()};
            for (const auto &blocker:outside.allBlockerBounds())
                EXPECT_FALSE(isCollision(body,blocker)) << door.id;
            ASSERT_EQ(world.nearbyTownDoor(), &door);
            ASSERT_EQ(world.townDoorRoom(door), &room);
            ASSERT_TRUE(world.setTownRoom(room.id,door.insidePoint));
            EXPECT_EQ(world.activeSpaceId().value(),"home_town."+std::string{room.id});
            EXPECT_EQ(world.nearbyTownDoor(), &door);
            EXPECT_EQ(world.observationKey().environment,RaidLightEnvironment::WeakIndoor);
            const auto &inside=world.playerEffectsGeometry();
            EXPECT_FALSE(inside.hasLineOfSight({80,80},{0,80}));
            EXPECT_FALSE(world.interactableFacility().has_value());
            EXPECT_TRUE(world.setTownRoom({},door.outdoorPoint));
            EXPECT_EQ(world.nearbyTownDoor(), &door);
            EXPECT_EQ(world.observationKey().environment,RaidLightEnvironment::DayOutdoor);
        }
    }
}

TEST(HomeRegionLayoutTest, PoliceStorageHasTwoIndependentBodyWidthExits)
{
    const auto *room=findHomeTownRoom("police");
    ASSERT_NE(room,nullptr);
    ASSERT_EQ(room->doors.size(),2U);
    // Distinct routes leave the same search point on different sides. Blocking
    // either route just outside the cabinet must leave the other one walkable.
    const Vec2 start=room->searchPoint;
    const std::array<std::vector<Vec2>,2> routes{{
        {{1056,292},{1136,292},{1136,480},{1106,480},{1106,666},{640,666},room->doors[0].insidePoint},
        {{1056,292},{986,292},{986,480},{150,480},room->doors[1].insidePoint}
    }};
    for (unsigned chosen=0;chosen<2;++chosen) {
        const Rect closed=chosen==0 ? Rect{{958,412},{56,14}} : Rect{{1108,412},{56,14}};
        Vec2 from=start;
        for (Vec2 to:routes[chosen]) {
            const int steps=1+static_cast<int>(std::hypot(to.x-from.x,to.y-from.y)/4);
            for (int i=0;i<=steps;++i) {
                float t=i/static_cast<float>(steps);
                const Rect body{{from.x+(to.x-from.x)*t-20,from.y+(to.y-from.y)*t-26},{40,52}};
                EXPECT_FALSE(isCollision(closed,body));
                for (Rect wall:room->walls) EXPECT_FALSE(isCollision(body,wall));
            }
            from=to;
        }
    }
}

TEST(HomeRegionLayoutTest, TownRoomEnemiesDoNotRefreshAndUseRealAdvancedProfiles)
{
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(), {}, "survey", kFixedHomeTownLayout);
    for (const auto id:{"police","factory"}) {
        const auto &room=*findHomeTownRoom(id);
        ASSERT_TRUE(world.setTownRoom(id,room.doors.back().insidePoint));
        const auto &enemies=world.perimeterEnemies();
        ASSERT_EQ(enemies.size(),2U);
        EXPECT_TRUE(isRunnerEnemyVariant(enemies[0].variant()));
        EXPECT_TRUE(isLowLungeEnemyVariant(enemies[1].variant()));
        for (const auto &enemy:enemies)
            for (Rect wall:room.walls) EXPECT_FALSE(isCollision(enemy.bounds(),wall));
        auto survivors=world.townRoomEnemySnapshots();
        survivors.erase(survivors.begin());
        survivors.front().health=3;
        survivors.front().position={118,170};
        ASSERT_TRUE(world.setTownRoom({},room.doors.front().outdoorPoint));
        ASSERT_TRUE(world.setTownRoom(id,room.doors.front().insidePoint,survivors,true));
        ASSERT_EQ(world.perimeterEnemies().size(),1U);
        EXPECT_EQ(world.perimeterEnemies().front().health(),3);
        EXPECT_EQ(world.townRoomEnemySnapshots(),survivors);
        ASSERT_TRUE(world.setTownRoom(id,room.doors.front().insidePoint,{},true));
        EXPECT_TRUE(world.perimeterEnemies().empty());
        EXPECT_TRUE(world.setTownRoom({},room.doors.front().outdoorPoint));
    }
}

TEST(HomeRegionLayoutTest, ClearanceRemovesOnlyEachCompletedPhysicalObstacle)
{
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(), {}, "survey", kFixedHomeTownLayout);
    for (const unsigned stage:{0U,1U,2U,3U,0U}) {
        world.setTownClearanceStage(stage);
        const auto &geometry=world.playerEffectsGeometry();
        const std::array<Vec2,3> rays{{{12400,3350},{12360,3590},{12500,3490}}};
        for (unsigned i=0;i<rays.size();++i)
            EXPECT_EQ(geometry.hasLineOfSight({rays[i].x-3,rays[i].y},{rays[i].x+3,rays[i].y}),i<stage);
        EXPECT_EQ(std::ranges::count_if(world.layout().props,[](const auto &prop){return prop.instanceId>=1000;}),3-stage);
    }
}

TEST(HomeRegionLayoutTest, FoundedTownPlotsAllowBodyWidthPathsToEveryFacilityAndHomeDoor)
{
    const auto &content=publishedContentRegistry();
    constexpr float step=20;
    for (const auto &plot:homePlotDefinitions(kFixedHomeTownLayout)) {
        SCOPED_TRACE(plot.id);
        auto profile=makeNewHomeProfile("town-access",content,kFixedHomeTownLayout);
        ASSERT_TRUE(executeHomeFounding(profile,content,plot.id,kFoundingRegion,plot.corePosition,
                                        {profile.revision,"claim-site"}).succeeded);
        for (const auto &[definition,normalized]:profile.baseFacilityLayout.placements.at(kFoundingRegion)) {
            const auto expected=homeTownFacilityCenter(plot.id,definition.value());
            ASSERT_TRUE(expected.has_value());
            EXPECT_FLOAT_EQ(normalized.x,expected->x);
            EXPECT_FLOAT_EQ(normalized.y,expected->y);
        }
        BaseWorld world;
        world.configureSite(kFoundingRegion.value(),{},std::string{plot.id},kFixedHomeTownLayout);
        auto walls=std::vector<Rect>{};
        for (const auto &b:world.layout().movementBlockers)
            if (isCollision(rect(plot.bounds),rect(b))) walls.push_back(rect(b));
        for (const auto &facility:world.facilities()) {
            for (const auto &other:walls) ASSERT_FALSE(isCollision(facility.bounds,other))
                << static_cast<int>(facility.kind);
            walls.push_back(facility.bounds); // reserve maximum installed footprint
        }
        const int cols=static_cast<int>(plot.bounds.size.x/step)+8,rows=static_cast<int>(plot.bounds.size.y/step)+8;
        const Vec2 origin{plot.bounds.position.x-70,plot.bounds.position.y-70};
        const auto cell=[&](Vec2 p) {
            return static_cast<int>(std::lround((p.y-origin.y)/step))*cols+
                static_cast<int>(std::lround((p.x-origin.x)/step));
        };
        const auto center=[&](int cell){return Vec2{origin.x+step*(cell%cols),origin.y+step*(cell/cols)};};
        const auto fits=[&](Vec2 p) {
            const Rect body{{p.x-20,p.y-26},{40,52}};
            return std::ranges::none_of(walls,[&](const Rect &wall){return isCollision(body,wall);});
        };
        ASSERT_TRUE(fits(plot.corePosition));
        int start=cell(plot.corePosition);
        ASSERT_TRUE(fits(center(start)));
        std::vector<bool> seen(cols*rows);
        std::queue<int> cells;
        cells.push(start);
        seen[start]=true;
        while(!cells.empty()) {
            const int at=cells.front();cells.pop();
            for(auto [dx,dy]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}) {
                const int x=at%cols+dx,y=at/cols+dy;
                if (x<0 || x>=cols || y<0 || y>=rows) continue;
                const int next=y*cols+x;
                if (!seen[next] && fits(center(next))) {seen[next]=true;cells.push(next);}
            }
        }
        for(const auto &facility:world.facilities()) {
            const auto access=baseFacilityAccessGeometry(facility);
            const Vec2 stand{access.entrancePoint.x,access.entrancePoint.y+28};
            EXPECT_TRUE(fits(stand)) << static_cast<int>(facility.kind);
            EXPECT_TRUE(seen[cell(stand)]) << static_cast<int>(facility.kind);
        }
        const auto &door=findHomeTownRoom(plot.id)->doors.front();
        EXPECT_TRUE(fits(door.outdoorPoint));
        EXPECT_TRUE(seen[cell(door.outdoorPoint)]);
        EXPECT_TRUE(seen[0]); // public perimeter around a closed parcel remains reachable
    }
}

TEST(HomeRegionLayoutTest, SurveyStreetGuardsCanBeBypassedAndSurviveClaimAndRoomReload)
{
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(), {}, "survey", kFixedHomeTownLayout);
    const auto original=world.townRoomEnemySnapshots();
    ASSERT_EQ(original.size(),5U);
    for (const auto &guard:world.perimeterEnemies()) {
        for (const auto &b:world.layout().movementBlockers) EXPECT_FALSE(isCollision(guard.bounds(),rect(b)));
        for (const auto &plot:homePlotDefinitions(kFixedHomeTownLayout))
            EXPECT_GT(std::hypot(guard.position().x-plot.corePosition.x,guard.position().y-plot.corePosition.y),880);
    }
    for (const auto id:{"police","factory"}) {
        const auto &room=*findHomeTownRoom(id);
        const Vec2 side=room.doors.back().outdoorPoint;
        float nearest=100000;
        for(const auto &state:original)
            nearest=std::min(nearest,std::hypot(side.x-state.position.x,side.y-state.position.y));
        EXPECT_LT(nearest,800);
        EXPECT_GT(nearest,100); // outside the threshold, never spawn on the player
    }
    auto saved=original;
    saved.erase(saved.begin());
    saved.front().health=2;
    ASSERT_TRUE(world.setTownRoom({}, {640,3500},saved,true));
    world.configureHomePerimeter(nullptr);
    EXPECT_EQ(world.townRoomEnemySnapshots(),saved);
    world.configureSite(kFoundingRegion.value(),{},"home_plot.town_c",kFixedHomeTownLayout);
    EXPECT_EQ(world.townRoomEnemySnapshots(),saved);
    const auto &police=*findHomeTownRoom("police");
    ASSERT_TRUE(world.setTownRoom(police.id,police.doors.back().insidePoint));
    ASSERT_TRUE(world.setTownRoom({},police.doors.front().outdoorPoint));
    EXPECT_EQ(world.townRoomEnemySnapshots(),saved);
    world.resetCombatForProfileLoad();
    EXPECT_EQ(world.townRoomEnemySnapshots(),original);
    BaseWorld legacy;
    EXPECT_TRUE(legacy.townRoomEnemySnapshots().empty());
}
