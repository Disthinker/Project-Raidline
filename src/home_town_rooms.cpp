#include "home_town_progress.h"
#include "home_town_rooms.h"
#include "home_town_spatial.h"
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

using Fixture=TownFixture;
// R5 contact rows are already measured, including the swept footprint
// of each safe leaf. Keep the walking plane stable as #4 empties.
constexpr Fixture policeProps[]{
    {"desk0",{{272,182},{96,38}},TownOcclusion::Low,0,0,0,182},
    {"chair0",{{300,220},{40,20}},TownOcclusion::Low,0,0,0,220},
    {"desk1",{{444,182},{96,38}},TownOcclusion::Low,0,0,0,182},
    {"chair1",{{472,220},{40,20}},TownOcclusion::Low,0,0,0,220},
    {"files298",{{596,180},{48,34}},TownOcclusion::Tall,0,0,0,180},
    {"files322",{{644,180},{48,34}},TownOcclusion::Tall,0,0,0,180},
    {"files396",{{792,180},{48,34}},TownOcclusion::Tall,0,0,0,180},
    {"CT14",{{702,180},{76,34}},TownOcclusion::Tall,0,0,0,180},
    {"waiting",{{296,562},{192,32}},TownOcclusion::Low,0,0,0,562},
    {"visitor",{{296,662},{192,32}},TownOcclusion::Low,0,0,0,662},
    {"fern",{{508,578},{46,22}},TownOcclusion::Low,0,0,0,578},
    {"hallplant",{{96,718},{46,22}},TownOcclusion::Low,0,0,0,718},
    {"staffplant",{{1122,706},{46,22}},TownOcclusion::Low,0,0,0,706},
    {"office-seat422",{{844,536},{40,20}},TownOcclusion::Low,0,0,0,536},
    {"office-seat501",{{1002,536},{40,20}},TownOcclusion::Low,0,0,0,536},
    {"reception",{{764,590},{298,36}},TownOcclusion::Low,0,0,0,590},
    {"dispenser",{{1156,590},{36,22}},TownOcclusion::Tall,0,0,0,590},
    {"safe1",{{924,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf1",{{924,194},{10,10}},TownOcclusion::Low,0,0,0,194},
    {"safe2",{{962,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf2",{{962,194},{14,8}},TownOcclusion::Low,0,0,0,194},
    {"safe3",{{1000,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf3",{{1000,194},{8,10}},TownOcclusion::Low,0,0,0,194},
    {"safe4",{{1038,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf4",{{1038,194},{12,8}},TownOcclusion::Low,0,0,0,194},
    {"safe5",{{1076,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf5",{{1076,194},{10,10}},TownOcclusion::Low,0,0,0,194},
    {"safe6",{{1114,174},{36,20}},TownOcclusion::Tall,0,0,0,174},
    {"leaf6",{{1114,194},{14,8}},TownOcclusion::Low,0,0,0,194},
};
constexpr Fixture foodProps[]{
    {"boxes",{{42,108},{84,24}},TownOcclusion::Narrow,2,2},
    {"stockRack",{{142,108},{190,18}},TownOcclusion::Tall,1,1},
    {"coldR",{{40,274},{190,36}},TownOcclusion::Tall,0,0,1},
    {"west",{{40,344},{32,158}},TownOcclusion::Tall,0,1},
    {"left",{{146,kTownIslandBlockerY},{36,66}},TownOcclusion::Narrow,1,1,1,kTownIslandRear},
    {"right",{{268,kTownIslandBlockerY},{36,66}},TownOcclusion::Narrow,1,1,1,kTownIslandRear},
    {"till",{{440,344},{52,106}},TownOcclusion::Low,1,0,0,344},
    {"tillBack",{{492,342},{144,42}},TownOcclusion::Low,0,0,1,344},
    {"basket",{{172,500},{30,18}},TownOcclusion::Low,1,1},
    {"basket2",{{222,500},{30,18}},TownOcclusion::Low,1,1},
};
constexpr Fixture houseProps[]{
    {"fridge",{{22,106},{52,38}},TownOcclusion::Tall,0,0},
    {"kitchen",{{76,104},{218,40}},TownOcclusion::Low,0,0},
    {"pantry",{{294,106},{74,38}},TownOcclusion::Tall,0,0},
    {"dining-table",{{184,222},{42,38}},TownOcclusion::Low,4,4},
    {"dining-left",{{158,234},{24,28}},TownOcclusion::Low,1,1},
    {"dining-right",{{252,234},{24,28}},TownOcclusion::Low,1,1},
    {"mirror",{{382,114},{48,28}},TownOcclusion::Tall,1,2},
    {"wc",{{430,112},{28,34}},TownOcclusion::Low,3,4},
    {"shower",{{460,104},{88,42}},TownOcclusion::Tall,0,0},
    {"sleep",{{622,100},{124,104}},TownOcclusion::Low,0,0},
    {"nightstand",{{568,92},{46,36}},TownOcclusion::Narrow,0,0},
    {"bed-fern",{{98,266},{28,16}},TownOcclusion::Narrow,2,1},
    {"sofa",{{552,372},{140,56}},TownOcclusion::Low,1,1},
    {"tea-table",{{578,446},{88,34}},TownOcclusion::Low,1,1},
    {"window-plant",{{696,378},{46,20}},TownOcclusion::Narrow,5,6},
    {"shoe-rack",{{244,400},{48,106}},TownOcclusion::Tall,1,1},
    {"entry-plant",{{482,488},{28,18}},TownOcclusion::Narrow,2,1},
    {"desk",{{98,382},{96,38}},TownOcclusion::Low,1,1},
    {"chair",{{128,444},{36,20}},TownOcclusion::Low,1,1},
    {"shelves",{{44,394},{48,34}},TownOcclusion::Tall,1,1},
    {"stand",{{36,476},{46,24}},TownOcclusion::Narrow,5,6},
};
constexpr Fixture toolsProps[]{
    {"corded",{{30,134},{96,38}},TownOcclusion::Tall,4,3},
    {"cases",{{546,134},{96,38}},TownOcclusion::Tall,4,3},
    {"drawers-0",{{144,130},{96,34}},TownOcclusion::Low,3,2},
    {"drawers-1",{{240,130},{96,34}},TownOcclusion::Low,1,3},
    {"drawers-2",{{336,130},{96,34}},TownOcclusion::Low,3,4},
    {"drawers-3",{{432,130},{96,34}},TownOcclusion::Low,3,2},
    {"fasteners",{{88,258},{96,36}},TownOcclusion::Tall,1,1},
    {"drivers",{{184,258},{96,36}},TownOcclusion::Tall,2,4},
    {"boxes",{{388,258},{96,36}},TownOcclusion::Tall,2,1},
    {"goods",{{484,258},{96,36}},TownOcclusion::Tall,2,1},
    {"bins",{{88,392},{96,36}},TownOcclusion::Low,2,1},
    {"retail",{{184,392},{96,36}},TownOcclusion::Low,4,3},
    {"register",{{418,384},{52,86}},TownOcclusion::Low,1,0,0,376},
    {"counter",{{470,374},{116,28}},TownOcclusion::Low,0,1,0,376},
    {"plant",{{28,448},{46,22}},TownOcclusion::Narrow,5,6},
    {"basket",{{244,464},{30,18}},TownOcclusion::Low,0,1},
};
constexpr Fixture clothesProps[]{
    {"staff",{{454,82},{96,28}},TownOcclusion::Tall,1,1},
    {"staff-stool",{{562,88},{48,20}},TownOcclusion::Low,4,5},
    {"change",{{26,130},{96,32}},TownOcclusion::Tall,1,1},
    {"mirror",{{124,138},{48,24}},TownOcclusion::Narrow,3,4},
    {"folded",{{192,126},{96,36}},TownOcclusion::Tall,1,2},
    {"folded-denim",{{288,126},{96,36}},TownOcclusion::Tall,4,5},
    {"fern",{{386,140},{46,22}},TownOcclusion::Narrow,5,6},
    {"rack",{{88,270},{96,34}},TownOcclusion::Tall,1,1},
    {"rack-dress",{{184,270},{96,34}},TownOcclusion::Tall,1,2},
    {"coats",{{336,272},{96,34}},TownOcclusion::Tall,2,2},
    {"denim",{{432,272},{96,34}},TownOcclusion::Tall,1,2},
    {"bench",{{120,384},{96,32}},TownOcclusion::Low,2,3},
    {"stand",{{48,400},{48,20}},TownOcclusion::Low,6,6},
    {"register",{{404,384},{52,86}},TownOcclusion::Low,1,0,0,376},
    {"counter",{{456,374},{116,28}},TownOcclusion::Low,0,1,0,376},
};

std::span<const Fixture> fixtures(std::string_view id) {
    if(id=="police") return policeProps;
    if(id=="food") return foodProps;
    if(id=="house") return houseProps;
    if(id=="tools") return toolsProps;
    if(id=="clothes") return clothesProps;
    return {};
}
HomeTownRoom furnished(HomeTownRoom room) {
    const auto rows=fixtures(room.id);
    room.furniture.assign(rows.begin(),rows.end());
    for(const auto &f:room.furniture) room.walls.push_back(f.bounds);
    return room;
}
bool sameBounds(Rect a,Rect b) {
    return a.position.x==b.position.x && a.position.y==b.position.y &&
           a.size.x==b.size.x && a.size.y==b.size.y;
}
const Fixture *fixture(const HomeTownRoom &room,std::size_t i) {
    if(i>=room.walls.size()) return nullptr;
    const auto &props=room.furniture;
    if(props.empty()) return nullptr;
    // Fast path verified by geometry, independent of the number of walls.
    const auto n=i+props.size()-room.walls.size();
    if(n<props.size() && sameBounds(room.walls[i],props[n].bounds)) return &props[n];
    for(const auto &p:props) if(sameBounds(room.walls[i],p.bounds)) return &p;
    return nullptr;
}

HomeTownRoom supplyRoom()
{
    // 334 x 273 native art. Only the planted feet of tall props block
    // movement. There is one exterior transition and a walkable internal sill.
    return furnished(HomeTownRoom{"food","便利店",Risk::Low,{668,546},supplyPoints[0],"食品货架",
        {
            {{0,0},{668,108}}, {{0,108},{40,410}}, {{340,108},{328,80}},
            {{40,188},{224,86}}, {{324,188},{344,86}},
            {{636,274},{32,244}}, {{0,518},{668,28}}},
            {{"front","正门",{2785,4438},supplyEntrance}}});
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
        furnished(HomeTownRoom{"tools","工具店",Risk::Medium,{672,512},townSupplyPoint(9),"五金架",
            {{{0,0},{672,106}},
             {{0,494},{672,18}},
             {{0,0},{18,512}},
             {{654,0},{18,512}}},
            {{"front","正门",{10824,4328},{336,438}}}}),
        room("repair","维修店",Risk::Medium,{680,560},{8488,3962},{210,230},"工具柜",
             {{{80,140},{234,44}},{{432,208},{96,140}}}),
        room("electronics","电子店",Risk::Medium,{680,520},{8912,3962},{435,200},"电池柜",
             {{{370,110},{200,44}},{{105,205},{122,104}}}),
        room("pharmacy","药店",Risk::Medium,{640,520},{9338,3962},{220,230},"药柜",
             {{{90,135},{270,46}},{{450,72},{70,205}}}),
        furnished(HomeTownRoom{"clothes","服装店",Risk::Medium,{640,496},townSupplyPoint(10),"衣架",
            {{{0,0},{640,106}},
             {{0,478},{640,18}},
             {{0,0},{18,496}},
             {{622,0},{18,496}},
             {{436,0},{14,264}},
             {{450,250},{94,14}},
             {{600,250},{22,14}}},
            {{"front","正门",{9880,4488},{320,422}}}}),
        room("school","小学",Risk::Medium,{1000,700},{7360,1792},{245,265},"教室储物柜",
             {{{80,130},{240,56}},{{410,80},{28,226}},{{625,280},{220,50}}}),
        room("clinic","诊所",Risk::Low,{820,600},{2150,3038},{245,225},"医用柜",
             {{{118,126},{258,48}},{{470,90},{32,220}},{{570,370},{136,54}}}),
        furnished(HomeTownRoom{"house","民房",Risk::Low,{768,544},townSupplyPoint(7),"厨房柜",
            {{{0,0},{768,106}},
             {{0,526},{768,18}},
             {{0,0},{18,544}},
             {{750,0},{18,544}},
             {{368,0},{14,310}},
             {{382,296},{48,14}},
             {{482,296},{66,14}},
             {{548,0},{14,310}},
             {{562,296},{6,14}},
             {{624,296},{126,14}}},
            {{"front","正门",{1150,5096},{384,470}}}}),
        room("apartments","居民区",Risk::Medium,{880,660},{8762,5222},{623,235},"住户储物柜",
             {{{530,122},{238,54}},{{385,84},{28,236}},{{120,465},{190,56}}}),
        // Exterior transition anchors stop on the visible entrance mat
        // and at the far end of the side passage. Adjacent jambs are merged.
        furnished(HomeTownRoom{"police","派出所",Risk::High,{1280,860},townSupplyPoint(kTownPoliceGun),"枪械保险柜",
            {{{0,0},{1280,68}},{{0,68},{78,710}},{{1202,68},{78,710}},
             {{236,68},{966,106}},
             {{236,174},{14,238}},{{566,174},{14,238}},{{866,174},{14,238}},
             {{78,412},{44,14}},{{178,412},{224,14}},{{458,412},{148,14}},
             {{662,412},{296,14}},{{1014,412},{94,14}},{{1164,412},{38,14}},
             {{236,554},{14,210}},
             {{78,764},{510,14}},{{692,764},{510,14}},{{0,778},{1280,82}}},
            {{"front","正门",{11360,3088},{640,746}},{"side","侧门",{10928,2876},{150,110}}}}),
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

std::size_t townFurnitureIndex(const HomeTownRoom &room,std::string_view key) noexcept {
    for(const auto &p:room.furniture) if(p.key==key)
        for(std::size_t i=0;i<room.walls.size();++i)
            if(sameBounds(room.walls[i],p.bounds)) return i;
    return room.walls.size();
}

TownOcclusion townOcclusion(const HomeTownRoom &room,std::size_t i) noexcept {
    const auto *p=fixture(room,i);
    return p ? p->kind : TownOcclusion::Solid;
}

Rect townFootprint(const HomeTownRoom &room,std::size_t wall) noexcept {
    const auto raw=room.walls[wall];
    const auto *p=fixture(room,wall);
    if(!p) return raw;
    const auto rear=p->rear ? p->rear : raw.position.y+10.F;
    return {{raw.position.x+2.F*p->left,rear},
            {raw.size.x-2.F*(p->left+p->right),raw.position.y+raw.size.y-rear-2.F*p->front}};
}

bool townBodyClear(const HomeTownRoom &room,Rect body) noexcept
{
    for (std::size_t i=0;i<room.walls.size();++i)
    {
        const auto contact=townWallContact(room,i,body);
        const auto wall=townFootprint(room,i);
        if (contact.position.x < wall.position.x+wall.size.x &&
            contact.position.x+contact.size.x > wall.position.x &&
            contact.position.y < wall.position.y+wall.size.y &&
            contact.position.y+contact.size.y > wall.position.y) return false;
    }
    return true;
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
           townBodyClear(room,{{center.x-half.x,center.y-half.y},kHomePlayerSize});
}

static bool clearSegment(const HomeTownRoom &room, Vec2 center, Vec2 point, const Rect *leaf=nullptr)
{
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
    return (!leaf || !blocked(*leaf)) && std::ranges::none_of(room.walls,blocked);
}

bool survivalVisible(std::string_view id, Vec2 eye, Vec2 target)
{
    for (const auto &zone:townPartitions(id))
        if (zone.contains(target)) return zone.contains(eye);
    return true;
}

bool townRoomVisible(std::string_view id,Vec2 eye,Vec2 point) {
    if(id=="food") return townSupplyInStock(eye)==townSupplyInStock(point);
    return survivalVisible(id,eye,point);
}

bool townGroundReachable(std::string_view id,Vec2 eye,Vec2 point,bool open) {
    if(id.empty()) return true; // Outdoor management retains its separate contract.
    if(id=="food") return townSupplyLineOfSight(eye,point,open);
    return survivalGroundReachable(id,eye,point);
}

bool survivalGroundReachable(std::string_view id,Vec2 eye,Vec2 point)
{
    const auto *room=findHomeTownRoom(id);
    return room && survivalVisible(id,eye,point) && point.x>=0 && point.x<room->size.x &&
           point.y>=0 && point.y<room->size.y && clearSegment(*room,eye,point);
}

bool survivalReachable(std::string_view id, Vec2 center, int index)
{
    if (index<7 || index>kTownPoliceAmmo ||
        id!=(index<=8?"house":index==9?"tools":index<=11?"clothes":"police")) return false;
    // Neighbouring open cabinets lie within the normal reach radius.
    // Only a position in front of door four can operate the shared inventory.
    if (index>=kTownPoliceGun && (center.x<1038 || center.x>=1074)) return false;
    const Vec2 p=townSupplyPoint(index);
    return std::hypot(center.x-p.x,center.y-p.y)<=56.F && survivalVisible(id,center,p) &&
        validHomeTownArrival(id,center,kHomePlayerSize,{}) && clearSegment(*findHomeTownRoom(id),center,p);
}

bool legacyPoliceArrival(Vec2 center) noexcept
{
    static const HomeTownRoom old=room("police","派出所",Risk::High,{1280,860},
        {11360,3088},{625,380},"保管柜",
        {{{455,165},{28,180}},{{773,475},{28,310}},{{480,145},{295,32}},
         {{270,480},{125,46}},{{860,280},{188,52}}});
    return center.x>=20 && center.y>=26 && center.x<=1260 && center.y<=834 &&
        townBodyClear(old,{{center.x-20,center.y-26},kHomePlayerSize});
}

Vec2 survivalSafeCenter(std::string_view id, Vec2 center)
{
    const auto &room=*findHomeTownRoom(id);
    const auto fits = [&](Vec2 p) {
        if (id!="police") return validHomeTownArrival(id,p,kHomePlayerSize,{});
        // Also used to restore full-size enemies and dropped items. Do not
        // place their centers inside a prop that only the player's feet miss.
        return validHomeTownArrival(id,p,kHomePlayerSize,{}) &&
            std::ranges::none_of(room.walls,[&](Rect wall) {
                return p.x+20>wall.position.x && p.x-20<wall.position.x+wall.size.x &&
                       p.y+26>wall.position.y && p.y-26<wall.position.y+wall.size.y;
            });
    };
    if (fits(center)) return center;
    Vec2 best=room.doors.front().insidePoint;
    float distance=std::numeric_limits<float>::max();
    for (float y=id=="police"?94.F:132.F; y<=room.size.y-44; y+=4)
        for (float x=38; x<=room.size.x-38; x+=4) {
            const float d=(center.x-x)*(center.x-x)+(center.y-y)*(center.y-y);
            if (d<distance && fits({x,y})) {
                best={x,y};
                distance=d;
            }
        }
    return best;
}

bool townSupplyLineOfSight(Vec2 center, Vec2 point, bool open)
{
    const auto &room = *findHomeTownRoom("food");
    const auto inside = [&](Vec2 p) {
        return p.x > 0 && p.y > 0 && p.x < room.size.x && p.y < room.size.y;
    };
    if (!inside(center) || !inside(point) || townSupplyInStock(center) != townSupplyInStock(point) ||
        (!open && townSupplyInStock(center))) return false;

    return clearSegment(room,center,point,open ? &kTownSupplyOpenLeaf : &closedLeaf);
}

Vec2 restoreTownCounterStop(const HomeTownRoom &room,Vec2 center) noexcept {
    const auto i=townFurnitureIndex(room,room.id=="food"?"till":"register");
    const auto j=townFurnitureIndex(room,room.id=="food"?"tillBack":"counter");
    if(i>=room.walls.size() || j>=room.walls.size())return center;
    const auto body=[&](Vec2 c){return Rect{{c.x-kHomePlayerSize.x/2,c.y-kHomePlayerSize.y/2},kHomePlayerSize};};
    auto foot=townContact(body(center),TownOcclusion::Low);
    const float toe=foot.position.y+foot.size.y;
    bool wasClear=true;
    for(auto n:{i,j}){
        auto r=townFootprint(room,n);
        if(foot.position.x>=r.position.x+r.size.x || foot.position.x+foot.size.x<=r.position.x)continue;
        if(toe>room.walls[n].position.y+10.F)wasClear=false;
    }
    const float edge=townFootprint(room,i).position.y;
    if(wasClear && toe>edge && toe<=edge+18.F && !townBodyClear(room,body(center))){
        Vec2 safe{center.x,center.y-(toe-edge)};
        if(townBodyClear(room,body(safe)))return safe;
    }
    return center;
}

Vec2 restoreTownIslandStop(Vec2 center, bool open)
{
    // Only the newly occupied strip can invalidate a previously legal save.
    // Never repair arbitrary collisions, invalid coordinates or stockroom access.
    const auto &room=*findHomeTownRoom("food");
    const Rect feet=townContact({{center.x-kHomePlayerSize.x*.5F,center.y-kHomePlayerSize.y*.5F},
                                 kHomePlayerSize},TownOcclusion::Narrow);
    const float toe=feet.position.y+feet.size.y;
    constexpr float formerRear=386.F;
    if (toe>kTownIslandRear && toe<=formerRear) {
        for (std::size_t i=0;i<room.walls.size();++i) {
            const auto base=townFootprint(room,i);
            if (base.position.y==kTownIslandRear && feet.position.x<base.position.x+base.size.x &&
                feet.position.x+feet.size.x>base.position.x)
                return townSupplySafePosition(center,open);
        }
    }
    return center;
}

Vec2 townSupplySafePosition(Vec2 center, bool open)
{
    if (townSupplyPositionValid(center,open)) return center;
    if (!std::isfinite(center.x) || !std::isfinite(center.y)) return supplyEntrance;
    const bool stock = open && townSupplyInStock(center);
    // Compute each possible stop from the same asymmetric contact used
    // during play. Only a wall or door expands by the full half-body.
    std::vector<float> xs{center.x}, ys{center.y,stockThreshold};
    const auto addEdges = [&](Rect obstacle,TownOcclusion kind) {
        const Rect contact=townContact({{-kHomePlayerSize.x/2,-kHomePlayerSize.y/2},kHomePlayerSize},kind);
        xs.push_back(obstacle.position.x-contact.position.x-contact.size.x);
        xs.push_back(obstacle.position.x+obstacle.size.x-contact.position.x);
        ys.push_back(obstacle.position.y-contact.position.y-contact.size.y);
        ys.push_back(obstacle.position.y+obstacle.size.y-contact.position.y);
    };
    const auto &room=*findHomeTownRoom("food");
    for (std::size_t i=0;i<room.walls.size();++i)
        addEdges(townFootprint(room,i),townOcclusion(room,i));
    addEdges(open ? kTownSupplyOpenLeaf : closedLeaf,TownOcclusion::Solid);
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
    static constexpr std::array<Vec2,5> fronts{{{192,176},{588,168},{230,326},{140,338},{502,146}}};
    if (index==kTownPoliceNote) return {740,258};
    if (index>=kTownPoliceGun && index<=kTownPoliceAmmo) return {1056,246};
    if (index>=7 && index<=11) return fronts[index-7];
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
