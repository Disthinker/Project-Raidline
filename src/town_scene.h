#pragma once
#include "rect.h"
#include <array>
#include <span>
#include <string_view>

// A room opts into content, never out of movement or interaction safety.
// The catalogue test rejects unknown rooms instead of silently assigning
// a legacy cache to new content.
enum class TownSearch { Unspecified, Grid, Cache, Homestead };
enum class TownArt { Geometry, Supply, Modular };
struct TownScene {
    std::string_view id;
    TownSearch search;
    TownArt art;
};
inline constexpr TownScene townScenes[]{
    {"food",TownSearch::Grid,TownArt::Supply},
    {"house",TownSearch::Grid,TownArt::Modular},
    {"tools",TownSearch::Grid,TownArt::Modular},
    {"clothes",TownSearch::Grid,TownArt::Modular},
    {"repair",TownSearch::Cache,TownArt::Geometry},
    {"electronics",TownSearch::Cache,TownArt::Geometry},
    {"pharmacy",TownSearch::Cache,TownArt::Geometry},
    {"school",TownSearch::Cache,TownArt::Geometry},
    {"clinic",TownSearch::Cache,TownArt::Geometry},
    {"apartments",TownSearch::Cache,TownArt::Geometry},
    {"police",TownSearch::Grid,TownArt::Modular},
    {"factory",TownSearch::Cache,TownArt::Geometry},
    {"home_plot.town_a",TownSearch::Homestead,TownArt::Geometry},
    {"home_plot.town_b",TownSearch::Homestead,TownArt::Geometry},
    {"home_plot.town_c",TownSearch::Homestead,TownArt::Geometry},

};
[[nodiscard]] constexpr TownScene townScene(std::string_view id) {
    for(const auto &s:townScenes) if(id==s.id) return s;
    return {id,TownSearch::Unspecified,TownArt::Geometry};
}
[[nodiscard]] constexpr bool survivalInterior(std::string_view id) {
    return townScene(id).art==TownArt::Modular;
}
[[nodiscard]] constexpr bool furnishedTownRoom(std::string_view id) {
    return townScene(id).art!=TownArt::Geometry;
}
[[nodiscard]] constexpr bool interactiveTownRoom(std::string_view id) {
    return townScene(id).search==TownSearch::Grid;
}

// The visible facade is outside the private cutaway. The traversal plane
// is the bottom of that facade, not the top of its sprite.
struct TownPartition {
    int left,right,back,front;
    [[nodiscard]] constexpr bool contains(Vec2 p) const {
        return p.x>=left && p.x<right && p.y<front;
    }
};
inline constexpr TownPartition housePartitions[]{{368,548,204,310},{548,768,204,310}};
inline constexpr TownPartition staffPartitions[]{{436,640,158,264}};
// Authored north-side cutaways: exterior passage, office, archive and
// equipment room. Both equipment thresholds enter the same partition.
inline constexpr TownPartition policePartitions[]{
    {78,236,320,426},{236,566,320,426},{566,866,320,426},{866,1202,320,426}
};
[[nodiscard]] constexpr std::span<const TownPartition> townPartitions(std::string_view id) {
    if(id=="police") return policePartitions;
    if(id=="house") return housePartitions;
    if(id=="clothes") return staffPartitions;
    return {};
}
[[nodiscard]] constexpr float sceneWindSpeed(bool indoors) { return indoors ? 0.F : 15.F; }
[[nodiscard]] bool townRoomVisible(std::string_view id,Vec2 eye,Vec2 point);
[[nodiscard]] bool townGroundReachable(std::string_view id,Vec2 eye,Vec2 point,bool open);
