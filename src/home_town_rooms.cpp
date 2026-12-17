#include "home_town_rooms.h"
#include "home_founding_types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {
using Risk = HomeTownRisk;

constexpr Vec2 supplyEntrance{370,486};
constexpr float stockThreshold = 274.F;
// The 56-unit clear opening plus the 4-unit hinge strip form a continuous
// blocker when shut, including for a projectile grazing the right jamb.
constexpr Rect closedLeaf{{264,264},{60,10}};
constexpr std::array<Vec2,7> supplyPoints{{
    {208,404},{242,420},{182,344},{405,406},{90,160},{282,158},{292,310}
}};

HomeTownRoom supplyRoom()
{
    // 334 x 273 native art. Only the planted feet of tall props block
    // movement. There is one exterior transition and a walkable internal sill.
    return {"food","便利店",Risk::Low,{668,546},supplyPoints[0],"食品货架",
        {
            {{0,0},{668,108}}, {{0,108},{40,410}}, {{340,108},{328,80}},
            {{40,188},{224,86}}, {{324,188},{344,86}},
            {{636,274},{32,244}}, {{0,518},{668,28}},
            {{42,108},{84,24}}, {{142,108},{190,18}}, // stock cartons and shelves
            {{40,274},{190,36}}, {{40,344},{32,158}}, // coolers and wall rack
            {{146,376},{36,66}}, {{268,376},{36,66}}, // islands
            {{440,344},{52,106}}, {{492,342},{144,42}}, // L-shaped checkout
            {{172,500},{30,18}}, {{222,500},{30,18}} // baskets
        },
        {{"front","正门",{2785,3922},supplyEntrance}}};
}

HomeTownRoom room(std::string_view id, std::string_view name, Risk risk,
                  Vec2 size, Vec2 outdoorDoor, Vec2 search, std::string_view container,
                  std::vector<Rect> partitions, std::vector<HomeTownDoor> extra = {})
{
    // Anchors are body centers on the accessible side of a wall. E operates
    // the threshold; frame edges physically enclose each independent space.
    const auto [w,h] = size;
    std::vector<Rect> walls{{{0,0},{w,22}},{{0,h-22},{w,22}},
                            {{0,22},{22,h-44}},{{w-22,22},{22,h-44}}};
    walls.insert(walls.end(), partitions.begin(), partitions.end());
    std::vector<HomeTownDoor> doors{{"front","正门",outdoorDoor,{w*.5F,h-74}}};
    doors.insert(doors.end(),extra.begin(),extra.end());
    return {id,name,risk,size,search,container,std::move(walls),std::move(doors)};
}
}

std::span<const HomeTownRoom> homeTownRooms()
{
    static const std::array rooms{
        supplyRoom(),
        room("supermarket","超市",Risk::Medium,{1120,800},{10825,3802},{740,210},"超市货架",
             {{{220,230},{82,300}},{{470,230},{82,300}},{{720,275},{82,255}}}),
        room("repair","维修店",Risk::Medium,{680,560},{8488,3962},{210,230},"工具柜",
             {{{80,140},{234,44}},{{432,208},{96,140}}}),
        room("electronics","电子店",Risk::Medium,{680,520},{8912,3962},{435,200},"电池柜",
             {{{370,110},{200,44}},{{105,205},{122,104}}}),
        room("pharmacy","药店",Risk::Medium,{640,520},{9338,3962},{220,230},"药柜",
             {{{90,135},{270,46}},{{450,72},{70,205}}}),
        room("clothes","服装店",Risk::Medium,{720,560},{9762,3962},{520,235},"衣架与背包",
             {{{430,135},{215,45}},{{185,200},{80,138}}}),
        room("school","小学",Risk::Medium,{1000,700},{7360,1792},{245,265},"教室储物柜",
             {{{80,130},{240,56}},{{410,80},{28,226}},{{625,280},{220,50}}}),
        room("clinic","诊所",Risk::Low,{820,600},{2150,3038},{245,225},"医用柜",
             {{{118,126},{258,48}},{{470,90},{32,220}},{{570,370},{136,54}}}),
        room("house","民房",Risk::Low,{640,500},{1150,4562},{202,195},"厨房柜",
             {{{80,100},{218,46}},{{390,275},{140,65}}}),
        room("apartments","居民区",Risk::Medium,{880,660},{8762,5222},{623,235},"住户储物柜",
             {{{530,122},{238,54}},{{385,84},{28,236}},{{120,465},{190,56}}}),
        room("police","派出所",Risk::High,{1280,860},{11360,3088},{625,380},"保管柜",
             {{{455,165},{28,180}},{{773,475},{28,310}},{{480,145},{295,32}},
              {{270,480},{125,46}},{{860,280},{188,52}}},
             {{"side","侧门",{10502,2560},{76,378}}}),
        room("factory","工厂",Risk::High,{1360,900},{11456,5022},{865,370},"设备操作台",
             {{{230,220},{190,117}},{{762,236},{234,60}},{{520,475},{125,119}}},
             {{"rear","后门",{11712,6178},{680,75}}}),
        room("home_plot.town_a","北院住宅",Risk::Low,{800,580},{6190,678},{230,228},"家用储物柜",
             {{{110,112},{242,54}},{{490,260},{140,70}}}),
        room("home_plot.town_b","中心仓房",Risk::Low,{1360,920},{6622,4260},{902,330},"仓房储物柜",
             {{{395,95},{34,275}},{{395,555},{34,250}},{{820,95},{34,160}},{{820,486},{34,320}}}),
        room("home_plot.town_c","西南小院",Risk::Low,{640,480},{1200,6313},{180,220},"小院储物柜",
             {{{68,108},{210,53}},{{392,253},{118,60}}})
    };
    return rooms;
}

const HomeTownRoom *findHomeTownRoom(std::string_view id)
{
    const auto rooms = homeTownRooms();
    const auto found = std::ranges::find(rooms,id,&HomeTownRoom::id);
    return found == rooms.end() ? nullptr : &*found;
}

Rect townSupplyDoorBounds()
{
    return closedLeaf;
}

bool townSupplyInStock(Vec2 center)
{
    return center.x >= 40 && center.x < 340 && center.y >= 108 && center.y < stockThreshold;
}

bool townSupplyPositionValid(Vec2 center, bool open)
{
    const auto &room = *findHomeTownRoom("food");
    constexpr Vec2 half{kHomePlayerSize.x / 2,kHomePlayerSize.y / 2};
    if (!std::isfinite(center.x) || !std::isfinite(center.y) ||
        center.x < half.x || center.y < half.y ||
        center.x > room.size.x - half.x || center.y > room.size.y - half.y ||
        (!open && townSupplyInStock(center))) return false;
    const auto overlaps = [center, half](Rect obstacle) {
        return center.x + half.x > obstacle.position.x &&
               center.x - half.x < obstacle.position.x + obstacle.size.x &&
               center.y + half.y > obstacle.position.y &&
               center.y - half.y < obstacle.position.y + obstacle.size.y;
    };
    return !overlaps(open ? kTownSupplyOpenLeaf : closedLeaf) &&
           std::ranges::none_of(room.walls,overlaps);
}

bool townSupplyLineOfSight(Vec2 center, Vec2 point, bool open)
{
    const auto &room = *findHomeTownRoom("food");
    const auto inside = [&](Vec2 p) {
        return p.x > 0 && p.y > 0 && p.x < room.size.x && p.y < room.size.y;
    };
    if (!inside(center) || !inside(point) || townSupplyInStock(center) != townSupplyInStock(point) ||
        (!open && townSupplyInStock(center))) return false;

    // Segment vs open rectangle. Touching an edge is allowed, crossing the
    // interior is not. Keep this domain query independent of the SDL/sim index.
    const auto blocked = [center,point](Rect wall) {
        float enter = 0.F, leave = 1.F;
        const auto clip = [&](float from, float to, float low, float high) {
            if (from == to) return from > low && from < high;
            float a = (low-from)/(to-from), b = (high-from)/(to-from);
            if (a > b) std::swap(a,b);
            enter = std::max(enter,a);
            leave = std::min(leave,b);
            return enter < leave;
        };
        return clip(center.x,point.x,wall.position.x,wall.position.x+wall.size.x) &&
               clip(center.y,point.y,wall.position.y,wall.position.y+wall.size.y);
    };
    return !blocked(open ? kTownSupplyOpenLeaf : closedLeaf) &&
           std::ranges::none_of(room.walls,blocked);
}

Vec2 townSupplySafePosition(Vec2 center, bool open)
{
    if (townSupplyPositionValid(center,open)) return center;
    if (!std::isfinite(center.x) || !std::isfinite(center.y)) return supplyEntrance;
    const bool stock = open && townSupplyInStock(center);
    // For an axis-aligned footprint the nearest free center lies on the
    // original axes or an obstacle edge expanded by half a player's body.
    std::vector<float> xs{center.x}, ys{center.y,stockThreshold};
    const auto addEdges = [&](Rect obstacle) {
        xs.push_back(obstacle.position.x - kHomePlayerSize.x / 2);
        xs.push_back(obstacle.position.x + obstacle.size.x + kHomePlayerSize.x / 2);
        ys.push_back(obstacle.position.y - kHomePlayerSize.y / 2);
        ys.push_back(obstacle.position.y + obstacle.size.y + kHomePlayerSize.y / 2);
    };
    for (const Rect wall : findHomeTownRoom("food")->walls) addEdges(wall);
    addEdges(open ? kTownSupplyOpenLeaf : closedLeaf);
    Vec2 best = stock ? supplyPoints[4] : supplyEntrance;
    float nearest = std::numeric_limits<float>::infinity();
    for (const float x : xs) {
        for (const float y : ys) {
            const float dx = x-center.x, dy = y-center.y;
            const float distance = dx*dx + dy*dy;
            if (distance >= nearest || townSupplyInStock({x,y}) != stock ||
                !townSupplyPositionValid({x,y},open)) continue;
            nearest = distance;
            best = {x,y};
        }
    }
    return best;
}

Vec2 townSupplyPoint(int index)
{
    if (index < 0 || index >= static_cast<int>(supplyPoints.size())) return {};
    return supplyPoints[static_cast<std::size_t>(index)];
}

bool townSupplyReachable(Vec2 center, int index, bool open)
{
    if (index < 0 || index >= static_cast<int>(supplyPoints.size()) ||
        (index == 6 && open) || !townSupplyPositionValid(center,open)) return false;
    const Vec2 point = townSupplyPoint(index);
    const float dx = point.x-center.x, dy = point.y-center.y;
    return dx*dx + dy*dy <= 56.F * 56.F && townSupplyLineOfSight(center,point,open);
}

std::optional<Vec2> homeTownFacilityCenter(std::string_view plotId,std::string_view facilityId)
{
    struct Centers { std::string_view facility; Vec2 a,b,c; };
    static constexpr std::array centers{
        Centers{"base_facility.warehouse",{200,210},{210,195},{830,455}},
        Centers{"base_facility.supply",{1560,200},{640,195},{1210,155}},
        Centers{"base_facility.allocation",{1745,600},{1060,520},{1260,795}},
        Centers{"base_facility.medical",{1430,800},{1440,865},{1205,476}},
        Centers{"base_facility.dormitory",{400,760},{640,875},{580,782}},
        Centers{"base_facility.kitchen_water",{750,650},{220,520},{210,795}},
        Centers{"base_facility.workshop",{1080,800},{640,535},{915,800}},
        Centers{"base_facility.generator",{1250,385},{1430,500},{200,550}},
        Centers{"base_facility.raid_gate",{1210,100},{1170,165},{830,105}}
    };
    const auto *plot=homePlotDefinition(plotId,kFixedHomeTownLayout);
    if (!plot) return std::nullopt;
    const auto row=std::ranges::find(centers,facilityId,&Centers::facility);
    if (row==centers.end()) return std::nullopt;
    const Vec2 point=plotId=="home_plot.town_a" ? row->a : plotId=="home_plot.town_b" ? row->b : row->c;
    return Vec2{point.x/plot->bounds.size.x,point.y/plot->bounds.size.y};
}
