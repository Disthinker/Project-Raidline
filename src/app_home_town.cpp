#include "app.h"
#include "authored_player_sprite.h"
#include "town_survival_art.h"
#include "home_town_rooms.h"
#include "home_town_progress.h"

#include <algorithm>
#include <cmath>

namespace
{
void fill(SDL_Renderer *renderer, SDL_FRect rect, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &rect);
}

bool visible(Rect view, Vec2 p, float margin = 0)
{
    return p.x + margin >= view.position.x && p.y + margin >= view.position.y &&
        p.x - margin <= view.position.x + view.size.x &&
        p.y - margin <= view.position.y + view.size.y;
}

SDL_Color doorColor(HomeTownRisk risk)
{
    switch (risk) {
    case HomeTownRisk::High: return {212, 107, 79, 255};
    case HomeTownRisk::Medium: return {201, 174, 108, 255};
    default: return {130, 194, 164, 255};
    }
}

void threshold(SDL_Renderer *renderer, Vec2 p, HomeTownRisk risk, bool opened)
{
    fill(renderer, {p.x - 24, p.y - 8, 48, 16}, {42, 50, 50, 255});
    if (opened) {
        fill(renderer, {p.x - 24, p.y - 16, 5, 21}, doorColor(risk));
        fill(renderer, {p.x + 19, p.y - 16, 5, 21}, doorColor(risk));
    } else {
        fill(renderer, {p.x - 23, p.y - 6, 46, 5}, doorColor(risk));
    }
    fill(renderer, {p.x - 23, p.y + 3, 46, 2}, {119, 124, 118, 255});
}
bool doorOpened(const HomeTownProgress &town, const HomeTownRoom &room, const HomeTownDoor &door)
{
    return town.openedDoors.contains(std::string(room.id) + "/" + std::string(door.id));
}

}

TownReveal App::townPlayerPose(Vec2 position,Vec2 size,PlayerMotionFrame frame)
{
    TownReveal pose;
    auto current=playerWeaponDraw_;
    if(!current.count) {
        AuthoredWeaponPoseFrame idle;
        idle.motion=frame;
        current=playerWeaponLayer_.compose(idle);
    }
    playerWeaponLayer_.revealPose(renderer_,playerAvatarBounds(position,size),current,pose);
    pose.fade=&townFade_;
    return pose;
}

void App::renderHomeTownInterior(const HomeTownRoom &room)
{
    const auto &world = gameFlow_.baseWorld();
    const Vec2 center{world.playerPosition().x+world.playerSize().x*.5F,
                      world.playerPosition().y+world.playerSize().y*.5F};
    const bool shop = room.id == "food";
    const auto &profile = gameSession_.profile();
    const auto expose=[&] {
        if(!playerWeaponLayer_.valid()) return;
        if(townFadeRoom_!=room.id) { townFadeRoom_=room.id; townFade_={}; }
        auto pose=townPlayerPose(world.playerPosition(),world.playerSize(),world.playerMotionFrame());
        pose.prepare=true;
        if(shop) {
            if(townSupplyArt_.clipAvatar(renderer_,profile.homeFounding.town.supply,center,[]{},true,&pose))
                townSupplyArt_.revealFloor(renderer_,room.id,townFade_.holes);
        } else if(survivalArt_ && survivalArt_->clipAvatar(renderer_,room.id,center,[]{},&pose))
            survivalArt_->revealFloor(renderer_,room.id,townFade_.holes);
    };
    if (room.id=="police" && survivalArt_)
        survivalArt_->syncPoliceCabinet(profile.homeFounding.town.supply);
    if (survivalArt_ && survivalArt_->interior(renderer_,room.id,center)) { expose(); return; }
    if (shop && townSupplyArt_.drawInterior(renderer_, profile.homeFounding.town.supply, center,
                                            projectWorldClock(profile.worldClock).completedDays)) {
        expose();
        if (!townSupplyInStock(center)) townSupplyWeather_.drawIndoor(renderer_);
        return;
    }
    const SDL_FRect floor{0, 0, room.size.x, room.size.y};
    if (furnishedTownRoom(room.id) || townScene(room.id).search==TownSearch::Unspecified) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Missing town interior: %.*s",int(room.id.size()),room.id.data());
        fill(renderer_,floor,{13,14,14,255});
        uiMessage_="室内场景绘制失败";
        return;
    }
    fill(renderer_, floor, {87, 83, 72, 255});
    const auto material = room.id == "clinic" || room.id == "pharmacy" ?
        FrontierSurfaceArt::SampleMaterial::Paver : FrontierSurfaceArt::SampleMaterial::Concrete;
    frontierSurfaceArt_.drawMaterialSample(renderer_, material, floor);
    for (const Rect &wall : room.walls) {
        const SDL_FRect face{wall.position.x, wall.position.y, wall.size.x, wall.size.y};
        fill(renderer_, face, {54, 58, 54, 255});
        fill(renderer_, {face.x, face.y, face.w, std::min(face.h, 5.0F)}, {141, 138, 117, 255});
    }
    for (const auto &door : room.doors) threshold(renderer_, door.insidePoint, room.risk,
        doorOpened(gameSession_.profile().homeFounding.town, room, door));
    const auto p = room.searchPoint;
    fill(renderer_, {p.x - 22, p.y - 12, 44, 24}, {69, 60, 44, 255});
    const auto &town = gameSession_.profile().homeFounding.town;
    const bool searched = town.depletedRooms.contains(std::string(room.id));
    fill(renderer_, {p.x - 20, p.y - 11, 40, 5},
        searched ? SDL_Color{108,100,84,255} : SDL_Color{170,146,94,255});
    fill(renderer_, {p.x - 4, p.y - 3, 8, 3}, {189, 183, 155, 255});
}

void App::renderHomeTownStreetDetails(Rect view)
{
    const auto &world = gameFlow_.baseWorld();
    const auto &local = world.outdoorPresentation({view.position,view.size});
    const Vec2 center{world.playerPosition().x+world.playerSize().x*.5F,
                      world.playerPosition().y+world.playerSize().y*.5F};
    const TownFade *streetFade=nullptr;
    if(!townFadeRoom_.empty()) { townFadeRoom_.clear(); townFade_={}; }
    if(survivalArt_ && playerWeaponLayer_.valid() && survivalArt_->nearStreetForeground(center)) {
        auto pose=townPlayerPose(world.playerPosition(),world.playerSize(),world.playerMotionFrame());
        pose.prepare=true;
        pose.keepContactEdge=false;
        if(!pose.ink.empty() && survivalArt_->clipStreet(renderer_,center,[]{},pose))
            streetFade=&townFade_;
    } else if(townFade_.initialized) townFade_={};
    // The fixed town uses dirt for fields. Follow terrain spans so public roads
    // cut the furrows at the same cell edges as the ground and tactical map.
    for (const auto &span : local.terrainSpans) {
        if (span.kind != RaidTerrainKind::Dirt) continue;
        const float left = std::max(view.position.x, span.firstColumn*80.0F+4);
        const float right = std::min(view.position.x+view.size.x,
            (span.firstColumn+span.length)*80.0F-4);
        const float top = span.row*80.0F;
        if (left >= right || top > view.position.y+view.size.y || top+80 < view.position.y) continue;
        for (float dy : {16.0F, 44.0F, 72.0F})
            fill(renderer_, {left,top+dy,right-left,3}, {83,75,54,255});
    }
    for (const auto &room : homeTownRooms())
        for (const auto &door : room.doors) {
            // One scene contains both station doors. Do not restamp the
            // facade at the side entrance or overlay the generic marker.
            if (room.id=="police" && door.id=="side") continue;
            if (survivalArt_ && visible(view,door.outdoorPoint,room.id=="police"?700.F:640.F) &&
                survivalArt_->street(renderer_,room.id,door.outdoorPoint,streetFade,center.y)) continue;
            if (room.id=="food" && visible(view, door.outdoorPoint, 640) &&
                townSupplyArt_.drawStreet(renderer_, door.outdoorPoint)) {
                townSupplyWeather_.drawStreet(renderer_,door.outdoorPoint);
                continue;
            }
            if (visible(view, door.outdoorPoint, 40))
                threshold(renderer_, door.outdoorPoint, room.risk,
                    doorOpened(gameSession_.profile().homeFounding.town, room, door));
        }
    if (const auto device = gameFlow_.townTowBounds()) {
        const auto p = device->position, s = device->size;
        if (visible(view, p, std::max(s.x,s.y))) {
            fill(renderer_, {p.x, p.y, s.x, s.y}, {53, 56, 52, 255});
            fill(renderer_, {p.x+6, p.y+8, s.x-12, s.y-16}, {154, 129, 67, 255});
            fill(renderer_, {p.x+12, p.y+14, s.x*.36F, s.y-28}, {78, 92, 90, 255});
        }
    }
}

void App::renderHomeTownSigns(Rect view, bool useVisibility)
{
    const auto label = [&](Vec2 p, std::string_view name) {
        if (visible(view, p, 40) && (!useVisibility || raidVisibilityV6_.visiblePoint(p)))
            renderWorldLabel(p.x - 22, p.y + 14, name);
    };
    if (const auto *room = gameFlow_.baseWorld().townRoom()) {
        for (const auto &door : room->doors) label(door.insidePoint, door.name);
        if (!interactiveTownRoom(room->id)) label(room->searchPoint, room->searchName);
        if (room->id == "home_plot.town_b") label(kHomeTownWarehouseAnnex, "仓房隔间");
        return;
    }
    for (const auto &room : homeTownRooms()) {
        for (const auto &door : room.doors) {
            if (!visible(view, door.outdoorPoint, 50)) continue;
            std::string name(room.name);
            name += room.risk == HomeTownRisk::High ? " · 高危 · " : " · ";
            name += door.name;
            label(door.outdoorPoint, name);
        }
    }
    label(kHomeTownMarketStall, "集市摊位");
    label(kHomeTownCulvertWork, "涵桥作业点");
    if (const auto tow = gameFlow_.townTowBounds())
        label({tow->position.x + tow->size.x*.5F, tow->position.y + tow->size.y*.5F}, "牵引设备");
}

std::string_view App::homeTownMapObjective() const
{
    const auto &founding = gameSession_.profile().homeFounding;
    if (!founding.established) return "西口出发 · 前往 A、B 或 C 院内标记，按 E 选定家址";
    if (founding.town.depletedRooms.contains("police") && !gameFlow_.merchantAvailable())
        return "返回已选家址院内，按 F 回应无线电联络";
    if (!founding.town.returnedFood) return "搜寻一份口粮，带回已选家址按 F 交粮";
    if (!founding.town.deviceRepaired) return "从南路进工厂后门，搜设备操作台，到厂前修复牵引设备";
    if (!homeTownExpeditionReady(gameSession_.profile())) return "厂前宽路 → 东口涵桥 · 在镇内侧完成清障";
    return "东口已通行 · 可从基地出击";
}

void App::renderHomeTownRoomMap(const HomeTownRoom &room, SDL_FRect panel, SDL_FRect chart)
{
    fill(renderer_, {0,0,1280,720}, {18, 25, 24, 255});
    uiFinalPanel(renderer_, panel);
    const float scale = std::min(chart.w/room.size.x, chart.h/room.size.y);
    const Vec2 start{chart.x + (chart.w-room.size.x*scale)*.5F,
                     chart.y + (chart.h-room.size.y*scale)*.5F};
    const auto project = [&](Vec2 p) { return Vec2{start.x+p.x*scale, start.y+p.y*scale}; };
    fill(renderer_, {start.x,start.y,room.size.x*scale,room.size.y*scale}, {73, 78, 68, 255});
    const auto &world = gameFlow_.baseWorld();
    const Vec2 here{world.playerPosition().x+world.playerSize().x*.5F,
                    world.playerPosition().y+world.playerSize().y*.5F};
    const bool shop=room.id=="food";
    const bool hideStock=shop&&!townSupplyInStock(here);
    for (const auto &wall : room.walls) {
        if (hideStock && wall.position.y<188) continue;
        if (!survivalVisible(room.id,here,wall.position)) continue;
        const auto p = project(wall.position);
        fill(renderer_, {p.x,p.y,wall.size.x*scale,wall.size.y*scale}, {124, 126, 109, 255});
    }
    const auto marker = [&](Vec2 at, std::string_view name, SDL_Color color) {
        const auto p = project(at);
        fill(renderer_, {p.x-4,p.y-4,8,8}, color);
        uiFinalTextAt(renderer_,uiTextRenderer_,p.x+6,p.y-8,name,130,13,1);
    };
    for (const auto &door : room.doors) marker(door.insidePoint, door.name, doorColor(room.risk));
    if (!shop) {
        if (!survivalInterior(room.id)) marker(room.searchPoint,room.searchName,{210,181,107,255});
    }
    else {
        if (hideStock)
            fill(renderer_,{start.x,start.y,room.size.x*scale,188*scale},{28,31,31,255});
        const auto &supply=gameSession_.profile().homeFounding.town.supply;
        if (!supply.doorOpen) {
            const auto box=townSupplyDoorBounds();
            const auto at=project(box.position);
            fill(renderer_,{at.x,at.y,box.size.x*scale,box.size.y*scale},{167,130,85,255});
        }
    }
    const auto player = project(here);
    SDL_SetRenderDrawColor(renderer_,233,239,226,255);
    const SDL_FRect cursor{player.x-7, player.y-7, 14, 14};
    SDL_RenderRect(renderer_, &cursor);
    uiFinalTextAt(renderer_,uiTextRenderer_,chart.x,76,room.name,600,18,1);
    uiFinalTextAt(renderer_,uiTextRenderer_,chart.x,638,"M / Esc 关闭",400,13,1);
}
