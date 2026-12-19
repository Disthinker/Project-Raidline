#pragma once
#include "home_town_rooms.h"
#include <algorithm>

[[nodiscard]] std::size_t townFurnitureIndex(const HomeTownRoom &,std::string_view key) noexcept;
[[nodiscard]] TownOcclusion townOcclusion(const HomeTownRoom &,std::size_t wall) noexcept;

// Both convenience-store islands use the same 1x surface: top at row 159,
// end face [197,220). Project its height onto the floor, not the shadow.
// The shared sight/shot blockers still start at y=376.
inline constexpr float kTownIslandRear = (159.F + (220.F-197.F))*2.F;
inline constexpr float kTownIslandBlockerY = 376.F;
[[nodiscard]] Vec2 restoreTownIslandStop(Vec2 center, bool open);

// Artwork anchors the standing contact row 35 units below body center.
// Only locomotion against furniture uses this stable inset between the shoes.
// Running and weapon poses do not resize it or push the actor sideways.
[[nodiscard]] Vec2 restoreTownCounterStop(const HomeTownRoom &,Vec2) noexcept;
inline constexpr float kTownSoleY=35.F;
[[nodiscard]] inline Rect townContact(Rect body,TownOcclusion kind) noexcept {
    if (kind==TownOcclusion::Solid) return body;
    const auto width=std::min(20.F,body.size.x);
    return {{body.position.x+(body.size.x-width)*.5F,
             body.position.y+body.size.y*.5F+kTownSoleY-12.F},{width,10.F}};
}
// The low sill in front of the fitting room must not catch a head
// extending above the walking plane. Keep the player's center outside.
inline Rect townWallContact(const HomeTownRoom &room,std::size_t i,Rect body) noexcept {
    if(room.id=="clothes" && i<room.walls.size() && room.walls[i].position.x==450 && room.walls[i].position.y==250) {
        const float half=body.size.y*.5F;
        return {{body.position.x+body.size.x*.25F,body.position.y+half},
                {body.size.x*.5F,half}};
    }
    return townContact(body,townOcclusion(room,i));
}
[[nodiscard]] Rect townFootprint(const HomeTownRoom &,std::size_t wall) noexcept;
[[nodiscard]] bool townBodyClear(const HomeTownRoom &,Rect body) noexcept;
