#include <gtest/gtest.h>

#include "base_world.h"
#include "collision.h"
#include "home_founding_types.h"
#include "home_town_progress.h"
#include "home_town_spatial.h"
#include "town_survival_art.h"
#include "ui_raid_visibility_v6.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr Vec2 safe{1056,246};
constexpr Vec2 archive{740,258};
constexpr Vec2 lobby{986,480};

TEST(TownArmamentArt, OnlyTheFourthSafeAndArchiveHaveSearchPositions)
{
    ASSERT_TRUE(interactiveTownRoom("police"));
    EXPECT_TRUE(survivalReachable("police",archive,kTownPoliceNote));
    EXPECT_FALSE(survivalReachable("police",safe,kTownPoliceNote));
    for (int i=kTownPoliceGun;i<=kTownPoliceAmmo;++i) {
        EXPECT_EQ(townSupplyPoint(i).x,safe.x);
        EXPECT_EQ(townSupplyPoint(i).y,safe.y);
        for (int slot=0;slot<6;++slot)
            EXPECT_EQ(survivalReachable("police",{942.F+slot*38,safe.y},i),slot==3);
        EXPECT_FALSE(survivalReachable("house",safe,i));
        EXPECT_FALSE(survivalReachable("police",{1056,310},i));
    }
    for (float x : {986.F,1136.F}) {
        EXPECT_FALSE(townRoomVisible("police",{x,426},safe));
        EXPECT_TRUE(townRoomVisible("police",{x,425},safe));
        EXPECT_FALSE(townRoomVisible("police",{x,425},archive));
    }
}

TEST(TownArmamentArt, OldCheckpointCorrectionPreservesThePublicApproach)
{
    const auto &room=*findHomeTownRoom("police");
    for (Vec2 p : {Vec2{640,786},Vec2{76,378},Vec2{625,380}}) {
        EXPECT_TRUE(legacyPoliceArrival(p));
        auto c=survivalSafeCenter("police",p);
        EXPECT_TRUE(validHomeTownArrival("police",c,kHomePlayerSize,{}));
        for(auto wall:room.walls)
            EXPECT_FALSE(isCollision({{c.x-20,c.y-26},kHomePlayerSize},wall));
    }
    EXPECT_FALSE(legacyPoliceArrival({470,260}));
    const auto region=generateFoundingHomeRegionLayout(kFoundingRegion.value(),"survey",kFixedHomeTownLayout);
    for(Vec2 p : {Vec2{11360,3088},Vec2{10502,2560},Vec2{11360,3330},Vec2{11084,3064}}) {
        auto c=restorePoliceExterior(p);
        if (p.y==3088 || p.y==2560) EXPECT_EQ(c.y,p.y);
        else EXPECT_NE(c.y,p.y);
        for(auto b:region.movementBlockers)
            EXPECT_FALSE(isCollision({{c.x-20,c.y-26},kHomePlayerSize},{b.position,b.size}));
    }
}

TEST(TownArmamentArt, BothRealEntrancesWalkToTheSameCabinetAndBack)
{
    BaseWorld world;
    world.configureSite(kFoundingRegion.value(),{},"survey",kFixedHomeTownLayout);
    const auto &room=*findHomeTownRoom("police");
    const auto center=[&] {
        return Vec2{world.playerPosition().x+20,world.playerPosition().y+26};
    };
    const auto walk=[&](Vec2 goal) {
        const auto p=center();
        const auto dx=goal.x-p.x,dy=goal.y-p.y;
        ASSERT_TRUE(std::abs(dx)<.01F || std::abs(dy)<.01F);
        BaseInput in;
        in.moveRight=dx>.01F;
        in.moveLeft=dx<-.01F;
        in.moveDown=dy>.01F;
        in.moveUp=dy<-.01F;
        for (float left=std::max(std::abs(dx),std::abs(dy)); left>.01F; left-=4.F)
            static_cast<void>(world.update(in,std::min(left,4.F)/240.F));
        EXPECT_NEAR(center().x,goal.x,.01F);
        EXPECT_NEAR(center().y,goal.y,.01F);
    };
    for(const auto &door:room.doors) {
        SCOPED_TRACE(door.id);
        const bool main=door.id=="front";
        const std::vector<Vec2> street=main
            ? std::vector<Vec2>{{11520,3500},{11520,3160},{11360,3160},door.outdoorPoint}
            : std::vector<Vec2>{{10502,2560},{10502,3160},{10928,3160},door.outdoorPoint};
        ASSERT_TRUE(world.setTownRoom({},street.front(),{},true));
        for(Vec2 p:street) walk(p);
        EXPECT_EQ(world.nearbyTownDoor(),&door);
        ASSERT_TRUE(world.setTownRoom(room.id,door.insidePoint,{},true));
        const std::vector<Vec2> path=main
            ? std::vector<Vec2>{door.insidePoint,{640,666},{1106,666},{1106,480},{1136,480},{1136,292},{1056,292},safe}
            : std::vector<Vec2>{door.insidePoint,{150,480},lobby,{986,292},{1056,292},safe};
        for(Vec2 p:path) walk(p);
        EXPECT_TRUE(survivalReachable(room.id,center(),kTownPoliceGun));
        for(auto it=path.rbegin();it!=path.rend();++it) walk(*it);
        EXPECT_EQ(world.nearbyTownDoor(),&door);
    }
}

TEST(TownArmamentArt, R5LayerSwitchIsLocalPersistentAndSealedAfterWorldEffects)
{
    constexpr int width=1280,height=860;
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    ASSERT_TRUE(surface);
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(surface.get()),SDL_DestroyRenderer};
    auto *r=renderer.get();
    ASSERT_TRUE(r);
    TownSurvivalArt art;
    const auto root=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets/maps/town_survival/v1/art";
    ASSERT_TRUE(art.load(r,root)) << SDL_GetError();
    const auto *room=findHomeTownRoom("police");
    HomeTownSupply supply;
    const auto frame=[&](Vec2 p) {
        art.syncPoliceCabinet(supply);
        EXPECT_TRUE(art.interior(r,room->id,p));
        TownSurvivalArt::sealHidden(r,room,p);
        EXPECT_TRUE(SDL_RenderPresent(r));
        std::vector<Uint32> result(width*height);
        for(int y=0;y<height;++y)
            std::memcpy(result.data()+width*y,static_cast<const Uint8*>(surface->pixels)+surface->pitch*y,width*4);
        return result;
    };
    const auto closed=frame(safe), hidden=frame(lobby);
    supply.remaining[kTownPoliceGun]=0;
    supply.remaining[kTownPoliceMagazine]=0;
    EXPECT_TRUE(frame(safe)==closed);
    supply.remaining[kTownPoliceAmmo]=0;
    EXPECT_TRUE(frame(lobby)==hidden);
    const auto open=frame(safe);
    int changed=0;
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        const int i=y*width+x;
        if(open[i]==closed[i]) continue;
        if(x<1038 || x>=1074 || y<106 || y>=208) FAIL() << x << "," << y;
        if(open[i]!=open[(y&~1)*width+(x&~1)]) FAIL()<<"unscaled pixel at "<<x<<","<<y;
        ++changed;
    }
    EXPECT_EQ(changed,637*4);
    supply=HomeTownSupply{};
    EXPECT_TRUE(frame(safe)==closed);

    // A late draw over a hidden room must also be concealed, even through
    // the door aperture. Exercise the complete native width (>512 columns).
    std::vector<BallisticBlocker> boxes;
    for (auto b:room->walls) boxes.push_back({boxes.size()+1,b});
    auto walls=RaidSpaceBlockerIndex::build(room->size,boxes);
    ASSERT_TRUE(walls);
    UiRaidVisibilityV6 vis;
    for (auto eye:{safe,lobby}) {
        const auto field=makeUiVisibilityField(eye,{0,-1},1.F,3.F,eye,0,0);
        vis.prepare(field,*walls,{},.5F,{{0,0},room->size},1,"police",room);
        art.receivers(vis,room->id);
        vis.drawVeil(r);
        if (eye.y==lobby.y) EXPECT_FALSE(vis.visiblePoint(safe));
    }
    SDL_SetRenderDrawColor(r,255,0,255,255);
    SDL_RenderClear(r);
    TownSurvivalArt::sealHidden(r,room,lobby);
    ASSERT_TRUE(SDL_RenderPresent(r));
    const auto *row=static_cast<const Uint32*>(surface->pixels)+150*surface->pitch/4;
    EXPECT_EQ(row[1056],hidden[150*width+1056]);
    ASSERT_TRUE(art.street(r,room->id,{700,486}));
}
} // namespace
