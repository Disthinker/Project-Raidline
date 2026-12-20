#include "home_region_layout.h"
#include "home_town_rooms.h"
#include "home_founding_types.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

#include "collision.h"
#include "stable_random.h"

namespace
{
constexpr float kCellSize{80.0F};
constexpr std::uint32_t kColumns{160U};
constexpr std::uint32_t kRows{90U};

std::uint64_t fnv1a(std::string_view text) noexcept
{
    std::uint64_t hash{1469598103934665603ULL};
    for (const unsigned char character : text)
    {
        hash ^= character;
        hash *= 1099511628211ULL;
    }
    return hash;
}

void hashValue(std::uint64_t &hash, std::uint64_t value) noexcept
{
    hash ^= value;
    hash *= 1099511628211ULL;
}

void hashFloat(std::uint64_t &hash, float value) noexcept
{
    hashValue(hash, std::bit_cast<std::uint32_t>(value));
}

bool overlapsWithMargin(ContentRect left, ContentRect right, float margin)
{
    const Rect expandedLeft{
        {left.position.x - margin, left.position.y - margin},
        {left.size.x + margin * 2.0F, left.size.y + margin * 2.0F}};
    return isCollision(expandedLeft, Rect{right.position, right.size});
}

bool rectTouchesRoad(
    ContentRect bounds,
    const std::vector<bool> &roadMask,
    bool requireRoad)
{
    const std::uint32_t firstColumn = static_cast<std::uint32_t>(
        std::clamp(std::floor(bounds.position.x / kCellSize),
                   0.0F, static_cast<float>(kColumns - 1U)));
    const std::uint32_t lastColumn = static_cast<std::uint32_t>(
        std::clamp(std::floor((bounds.position.x + bounds.size.x - 1.0F) /
                              kCellSize),
                   0.0F, static_cast<float>(kColumns - 1U)));
    const std::uint32_t firstRow = static_cast<std::uint32_t>(
        std::clamp(std::floor(bounds.position.y / kCellSize),
                   0.0F, static_cast<float>(kRows - 1U)));
    const std::uint32_t lastRow = static_cast<std::uint32_t>(
        std::clamp(std::floor((bounds.position.y + bounds.size.y - 1.0F) /
                              kCellSize),
                   0.0F, static_cast<float>(kRows - 1U)));
    bool touches{};
    for (std::uint32_t row = firstRow; row <= lastRow; ++row)
        for (std::uint32_t column = firstColumn; column <= lastColumn; ++column)
            touches = touches || roadMask[row * kColumns + column];
    return requireRoad ? touches : !touches;
}

void appendRoadCell(
    HomeRegionLayout &layout,
    std::vector<bool> &roadMask,
    std::uint32_t column,
    std::uint32_t row,
    RaidOutdoorRoadKind kind)
{
    if (column >= kColumns || row >= kRows)
        return;
    const std::size_t index = row * kColumns + column;
    if (!roadMask[index])
    {
        roadMask[index] = true;
        layout.roadCells.push_back(RaidOutdoorRoadCell{
            static_cast<std::uint16_t>(column),
            static_cast<std::uint16_t>(row), kind});
    }
}

void appendHorizontalRoad(
    HomeRegionLayout &layout,
    std::vector<bool> &roadMask,
    std::uint32_t centerRow,
    std::uint32_t width,
    RaidOutdoorRoadKind kind)
{
    const std::uint32_t first = centerRow - width / 2U;
    for (std::uint32_t row = first; row < first + width; ++row)
        for (std::uint32_t column{}; column < kColumns; ++column)
            appendRoadCell(layout, roadMask, column, row, kind);
}

void appendVerticalRoad(
    HomeRegionLayout &layout,
    std::vector<bool> &roadMask,
    std::uint32_t centerColumn,
    std::uint32_t width,
    RaidOutdoorRoadKind kind)
{
    const std::uint32_t first = centerColumn - width / 2U;
    for (std::uint32_t column = first; column < first + width; ++column)
        for (std::uint32_t row{}; row < kRows; ++row)
            appendRoadCell(layout, roadMask, column, row, kind);
}

ContentRect parcelForSite(std::uint64_t seed)
{
    constexpr std::array<std::uint32_t, 4> columns{10U, 50U, 90U, 130U};
    constexpr std::array<std::uint32_t, 3> rows{7U, 38U, 69U};
    const std::uint32_t column = columns[seed % columns.size()];
    const std::uint32_t row = rows[(seed >> 8U) % rows.size()];
    return ContentRect{{column * kCellSize, row * kCellSize},
                       {20.0F * kCellSize, 14.0F * kCellSize}};
}

RaidTerrainKind terrainForBand(std::uint32_t row, std::uint32_t band)
{
    if (row < 30U)
        return band == 0U ? RaidTerrainKind::Grass
                          : band == 1U ? RaidTerrainKind::Concrete
                                       : RaidTerrainKind::Dirt;
    if (row < 60U)
        return band == 0U ? RaidTerrainKind::Concrete
                          : band == 1U ? RaidTerrainKind::Asphalt
                                       : RaidTerrainKind::Dirt;
    return band == 0U ? RaidTerrainKind::Grass
                      : band == 1U ? RaidTerrainKind::Dirt
                                   : RaidTerrainKind::Concrete;
}

Vec2 propSize(RaidOutdoorPropKind kind, bool rotated) noexcept
{
    Vec2 result{};
    switch (kind)
    {
    case RaidOutdoorPropKind::Factory: result = {720.0F, 420.0F}; break;
    case RaidOutdoorPropKind::Warehouse: result = {560.0F, 360.0F}; break;
    case RaidOutdoorPropKind::Container: result = {192.0F, 80.0F}; break;
    case RaidOutdoorPropKind::EngineeringEquipment:
        result = {240.0F, 144.0F}; break;
    case RaidOutdoorPropKind::Car: result = {224.0F, 96.0F}; break;
    case RaidOutdoorPropKind::Truck: result = {400.0F, 128.0F}; break;
    case RaidOutdoorPropKind::RoadBarrier: result = {160.0F, 64.0F}; break;
    case RaidOutdoorPropKind::Debris: result = {48.0F, 48.0F}; break;
    }
    if (rotated)
        std::swap(result.x, result.y);
    return result;
}

void appendProps(
    HomeRegionLayout &layout,
    const std::vector<bool> &roadMask,
    Pcg32 &random,
    RaidOutdoorPropKind kind,
    std::uint32_t count)
{
    const bool roadProp = kind == RaidOutdoorPropKind::Car ||
        kind == RaidOutdoorPropKind::Truck ||
        kind == RaidOutdoorPropKind::RoadBarrier;
    const bool collidable = kind != RaidOutdoorPropKind::Debris;
    for (std::uint32_t ordinal{}; ordinal < count; ++ordinal)
    {
        bool placed{};
        for (std::uint32_t attempt{}; attempt < 600U && !placed; ++attempt)
        {
            const bool rotated = random.bounded(2U) != 0U;
            const Vec2 size = propSize(kind, rotated);
            const float x = static_cast<float>(random.bounded(
                static_cast<std::uint32_t>((layout.worldSize.x - size.x -
                                            160.0F) / 40.0F))) * 40.0F + 80.0F;
            const float y = static_cast<float>(random.bounded(
                static_cast<std::uint32_t>((layout.worldSize.y - size.y -
                                            160.0F) / 40.0F))) * 40.0F + 80.0F;
            const ContentRect candidate{{x, y}, size};
            if (overlapsWithMargin(candidate, layout.baseParcel, 120.0F) ||
                !rectTouchesRoad(candidate, roadMask, roadProp))
                continue;
            bool overlaps{};
            for (const RaidOutdoorPropSnapshot &existing : layout.props)
            {
                if (overlapsWithMargin(candidate, existing.bounds,
                                       kind == RaidOutdoorPropKind::Debris
                                           ? 12.0F : 32.0F))
                {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps)
                continue;
            const std::uint32_t instanceId =
                static_cast<std::uint32_t>(layout.props.size() + 1U);
            layout.props.push_back(RaidOutdoorPropSnapshot{
                instanceId, kind,
                static_cast<RaidOutdoorPropState>(random.bounded(4U)),
                candidate, static_cast<std::uint8_t>(rotated ? 1U : 0U),
                collidable});
            if (collidable)
                layout.movementBlockers.push_back(candidate);
            placed = true;
        }
    }
}
}

HomeRegionLayout generateHomeRegionLayout(std::string_view siteDefinitionId)
{
    HomeRegionLayout layout;
    layout.siteDefinitionId = siteDefinitionId.empty()
        ? "regional_base_site.greyline_yard" : std::string{siteDefinitionId};
    const std::uint64_t seed = fnv1a(layout.siteDefinitionId);
    layout.baseParcel = parcelForSite(seed);

    layout.districts = {
        {1U, HomeRegionDistrictKind::Industrial,
         {{0.0F, 0.0F}, {4266.0F, 2400.0F}}, {1800.0F, 760.0F}},
        {2U, HomeRegionDistrictKind::Logistics,
         {{4266.0F, 0.0F}, {4267.0F, 2400.0F}}, {6100.0F, 760.0F}},
        {3U, HomeRegionDistrictKind::RoadsideService,
         {{8533.0F, 0.0F}, {4267.0F, 2400.0F}}, {10400.0F, 760.0F}},
        {4U, HomeRegionDistrictKind::Highway,
         {{0.0F, 2400.0F}, {12800.0F, 2400.0F}}, {6000.0F, 3120.0F}},
        {5U, HomeRegionDistrictKind::OpenGround,
         {{0.0F, 4800.0F}, {4266.0F, 2400.0F}}, {1800.0F, 5600.0F}},
        {6U, HomeRegionDistrictKind::Greenbelt,
         {{4266.0F, 4800.0F}, {4267.0F, 2400.0F}}, {6100.0F, 5600.0F}},
        {7U, HomeRegionDistrictKind::Industrial,
         {{8533.0F, 4800.0F}, {4267.0F, 2400.0F}}, {10400.0F, 5600.0F}},
        {8U, HomeRegionDistrictKind::Base,
         layout.baseParcel,
         {layout.baseParcel.position.x + layout.baseParcel.size.x * 0.5F,
          layout.baseParcel.position.y + 72.0F}}};

    for (std::uint32_t row{}; row < kRows; ++row)
    {
        constexpr std::array<std::uint16_t, 3> starts{0U, 54U, 107U};
        constexpr std::array<std::uint16_t, 3> lengths{54U, 53U, 53U};
        for (std::uint32_t band{}; band < 3U; ++band)
            layout.terrainSpans.push_back(RaidTerrainSpan{
                static_cast<std::uint16_t>(row), starts[band], lengths[band],
                terrainForBand(row, band)});
    }
    Pcg32 terrainRandom{seed ^ 0x7465727261696eULL};
    for (std::uint32_t puddle{}; puddle < 72U; ++puddle)
    {
        const std::uint16_t length = static_cast<std::uint16_t>(
            1U + terrainRandom.bounded(4U));
        layout.terrainSpans.push_back(RaidTerrainSpan{
            static_cast<std::uint16_t>(terrainRandom.bounded(kRows)),
            static_cast<std::uint16_t>(
                terrainRandom.bounded(kColumns - length)),
            length, RaidTerrainKind::Puddle});
    }

    std::vector<bool> roadMask(kColumns * kRows, false);
    appendHorizontalRoad(layout, roadMask, 30U, 4U,
                         RaidOutdoorRoadKind::Primary);
    appendHorizontalRoad(layout, roadMask, 60U, 4U,
                         RaidOutdoorRoadKind::Primary);
    appendVerticalRoad(layout, roadMask, 40U, 4U,
                       RaidOutdoorRoadKind::Secondary);
    appendVerticalRoad(layout, roadMask, 80U, 4U,
                       RaidOutdoorRoadKind::Primary);
    appendVerticalRoad(layout, roadMask, 120U, 4U,
                       RaidOutdoorRoadKind::Secondary);

    const std::uint32_t baseFirstColumn = static_cast<std::uint32_t>(
        layout.baseParcel.position.x / kCellSize);
    const std::uint32_t baseLastColumn = static_cast<std::uint32_t>(
        (layout.baseParcel.position.x + layout.baseParcel.size.x) /
        kCellSize) - 1U;
    const std::uint32_t baseCenterColumn = static_cast<std::uint32_t>(
        (layout.baseParcel.position.x + layout.baseParcel.size.x * 0.5F) /
        kCellSize);
    const std::uint32_t baseCenterRow = static_cast<std::uint32_t>(
        (layout.baseParcel.position.y + layout.baseParcel.size.y * 0.5F) /
        kCellSize);
    const std::uint32_t nearestVertical =
        std::min({40U, 80U, 120U}, [&](std::uint32_t left, std::uint32_t right)
                 { return std::abs(static_cast<int>(left) -
                                   static_cast<int>(baseCenterColumn)) <
                          std::abs(static_cast<int>(right) -
                                   static_cast<int>(baseCenterColumn)); });
    const std::uint32_t parcelRoadEdge = nearestVertical < baseFirstColumn
        ? baseFirstColumn - 1U : baseLastColumn + 1U;
    for (std::uint32_t column = std::min(parcelRoadEdge, nearestVertical);
         column <= std::max(parcelRoadEdge, nearestVertical); ++column)
        for (std::uint32_t width{}; width < 2U; ++width)
            appendRoadCell(layout, roadMask, column,
                           std::min(kRows - 1U, baseCenterRow + width),
                           RaidOutdoorRoadKind::Access);

    Pcg32 propRandom{seed ^ 0x70726f7073ULL};
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Factory, 10U);
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Warehouse, 16U);
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Container, 36U);
    appendProps(layout, roadMask, propRandom,
                RaidOutdoorPropKind::EngineeringEquipment, 20U);
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Car, 32U);
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Truck, 14U);
    appendProps(layout, roadMask, propRandom,
                RaidOutdoorPropKind::RoadBarrier, 22U);
    appendProps(layout, roadMask, propRandom, RaidOutdoorPropKind::Debris, 120U);

    layout.layoutHash = homeRegionLayoutHash(layout);
    return layout;
}

namespace
{
using Road = RaidRoadSegment;
using Kind = RaidOutdoorRoadKind;
using Risk = HomeTownRisk;

constexpr std::array kTownRoads{
    Road{0,55,10,55,Kind::Primary}, Road{10,55,32,55,Kind::Primary},
    Road{32,55,75,55,Kind::Primary}, Road{75,55,126,55,Kind::Primary},
    Road{126,55,158,55,Kind::Primary}, Road{158,55,179,55,Kind::Primary},
    Road{179,55,200,55,Kind::Primary}, Road{126,24,126,55,Kind::Secondary},
    Road{126,55,126,89,Kind::Secondary}, Road{179,55,179,78,Kind::Secondary},
    Road{73,24,100,24,Kind::Access}, Road{100,19,100,24,Kind::Access},
    Road{100,24,126,24,Kind::Access}, Road{126,24,184,24,Kind::Access},
    Road{184,24,184,30,Kind::Access}, Road{158,40,158,55,Kind::Access},
    Road{158,24,158,40,Kind::Access},
    Road{158,40,164,40,Kind::Access}, Road{10,55,10,89,Kind::Access},
    Road{10,89,10,105,Kind::Access}, Road{10,105,12,105,Kind::Access},
    Road{10,89,32,89,Kind::Access}, Road{32,55,32,89,Kind::Access},
    Road{32,89,49,89,Kind::Access}, Road{49,89,49,104,Kind::Access},
    Road{49,89,126,89,Kind::Access}, Road{49,104,183,104,Kind::Access},
    Road{183,96,183,104,Kind::Access}, Road{75,55,75,73,Kind::Access},
    Road{75,73,78,73,Kind::Access},
};

struct TownPlace
{
    std::string_view id;
    std::string_view name;
    ContentRect bounds;
    Risk risk;
};

constexpr std::array kTownPlaces{
    TownPlace{"food","便利店",{{2565,3980},{448,400}},Risk::Low},
    TownPlace{"tools","工具店",{{10524,3860},{600,410}},Risk::Medium},
    TownPlace{"repair","维修店",{{8290,4020},{395,640}},Risk::Medium},
    TownPlace{"electronics","电子店",{{8715,4020},{395,640}},Risk::Medium},
    TownPlace{"pharmacy","药店",{{9140,4020},{395,640}},Risk::Medium},
    TownPlace{"clothes","服装店",{{9608,4020},{544,410}},Risk::Medium},
    TownPlace{"market","集市",{{4300,2500},{1320,710}},Risk::Medium},
    TownPlace{"school","小学",{{6800,1850},{1120,1150}},Risk::Medium},
    TownPlace{"clinic","诊所",{{1500,2220},{1300,760}},Risk::Low},
    TownPlace{"house","民房",{{818,4620},{664,418}},Risk::Low},
    TownPlace{"apartments","居民区",{{8460,5200},{1470,980}},Risk::Medium},
    TownPlace{"police","派出所",{{10560,1960},{1600,1070}},Risk::High},
    TownPlace{"factory","工厂",{{10560,5080},{1680,1040}},Risk::High},
    TownPlace{"fields_west","田地",{{400,260},{3920,1250}},Risk::Low},
    TownPlace{"fields_north","田地",{{5160,1280},{1160,760}},Risk::Low},
    TownPlace{"fields_south","田地",{{3430,6730},{4800,380}},Risk::Low},
    TownPlace{"east_culvert","东口涵桥",{{12230,3240},{530,530}},Risk::Medium},
};

// Registered from the station entrance at (350,214) art pixels, with
// room for the player's center 58 units south of the actual threshold.
// The patrol car occupies the first parking lane on the real town road.
constexpr ContentRect stationRect(int x,int y,int w,int h) {
    return {{10660.F+2*x,2602.F+2*y},{2.F*w,2.F*h}};
}
constexpr auto stationWing=stationRect(98,0,72,108);
constexpr auto stationMain=stationRect(170,8,360,206);
constexpr auto stationCar=stationRect(282,354,92,30);
constexpr std::array stationDetails{
    stationRect(285,207,19,11),stationRect(400,207,19,11),
    // A post is drawn through rows 221..235. Its solid section ends at
    // row 230 so the normal 52-unit player can pass on the doorstep.
    stationRect(210,224,7,6),stationRect(255,224,7,6),
    stationRect(303,224,7,6),stationRect(394,224,7,6),
    stationRect(445,224,7,6),stationRect(490,224,7,6),
    stationRect(53,230,22,15),stationRect(541,230,22,15)
};

ContentRect townRoadBounds(const Road &road)
{
    const float half=64.F*raidRoadHalfWidthTiles(road.kind);
    return {{road.x1*64.F-half,road.y1*64.F-half},
        {(road.x2-road.x1)*64.F+2.F*half,(road.y2-road.y1)*64.F+2.F*half}};
}

bool townContains(ContentRect bounds, Vec2 p)
{
    return p.x>=bounds.position.x && p.x<bounds.position.x+bounds.size.x &&
           p.y>=bounds.position.y && p.y<bounds.position.y+bounds.size.y;
}

HomeRegionLayout generateFixedHomeTown(std::string_view site, std::string_view plotId)
{
    using Prop = RaidOutdoorPropKind;
    HomeRegionLayout layout;
    layout.siteDefinitionId=site;
    layout.layoutVersion=kFixedHomeTownLayout;
    const auto *selected=homePlotDefinition(plotId,kFixedHomeTownLayout);
    layout.baseParcel=selected ? selected->bounds : kHomeTownSurveyCamp;
    layout.districts.push_back({1,HomeRegionDistrictKind::Base,layout.baseParcel,
        layout.baseParcel.position,selected ? std::string_view{} : "西口",Risk::Low});
    const auto prop=[&](Prop kind, ContentRect bounds) {
        layout.props.push_back({static_cast<std::uint32_t>(1+layout.props.size()),kind,
            RaidOutdoorPropState::Weathered,bounds,0,true});
        layout.movementBlockers.push_back(bounds);
    };
    for (const auto &place : kTownPlaces) {
        const bool field=place.id.starts_with("fields_");
        layout.districts.push_back({static_cast<std::uint16_t>(1+layout.districts.size()),
            field ? HomeRegionDistrictKind::TownField : HomeRegionDistrictKind::TownLandmark,
            place.bounds,{place.bounds.position.x+12,place.bounds.position.y-38},
            place.name,place.risk,place.id});
        // The district extends to the north road, but the station itself
        // sits at its southern edge. Leave a text row above its west wing.
        if (place.id=="police")
            layout.districts.back().labelPosition={stationWing.position.x+12,stationWing.position.y-192};
        if (field || place.id=="east_culvert") continue;
        if (place.id=="market") {
            for (const float x : {4400.F,4860.F,5290.F}) prop(Prop::Debris,{{x,2630},{240,100}});
        } else if (place.id=="apartments") {
            for (const float x : {8500.F,9360.F}) prop(Prop::Warehouse,{{x,5280},{525,690}});
        } else if (place.id=="police") {
            prop(Prop::Warehouse,stationMain);
        } else prop(place.id=="factory" ? Prop::Factory : Prop::Warehouse,place.bounds);
    }
    for (const auto &plot : homePlotDefinitions(kFixedHomeTownLayout))
        for (const auto &structure : plot.fixedBlockers) prop(Prop::Warehouse,structure);
    // Append new objects so downstream legacy prop instance IDs stay stable.
    prop(Prop::Warehouse,stationWing);
    for(const auto &foot:stationDetails) prop(Prop::Debris,foot);
    prop(Prop::Car,stationCar);
    updateTownCulvertGeometry(layout,0);

    std::array<ContentRect,kTownRoads.size()> roads{};
    std::transform(kTownRoads.begin(),kTownRoads.end(),roads.begin(),townRoadBounds);
    std::vector<bool> occupied(kColumns*kRows);
    for (std::uint32_t row=0;row<kRows;++row) for (std::uint32_t col=0;col<kColumns;++col) {
        const Vec2 mid{(col+.5F)*kCellSize,(row+.5F)*kCellSize};
        RaidTerrainKind terrain=RaidTerrainKind::Grass;
        for (const auto &district : layout.districts) if (townContains(district.bounds,mid)) {
            terrain=district.kind==HomeRegionDistrictKind::TownField ? RaidTerrainKind::Dirt : RaidTerrainKind::Concrete;
            break;
        }
        // Store the actual substrate before quantizing the simulation road
        // class. 64-unit curb stamps can expose part of an 80-unit terrain cell.
        auto &under=layout.fixedTownArt.terrainSpans;
        if(!under.empty() && under.back().row==row && under.back().kind==terrain)++under.back().length;
        else under.push_back({static_cast<std::uint16_t>(row),static_cast<std::uint16_t>(col),1,terrain});
        for (std::size_t i=0;i<roads.size();++i) if (townContains(roads[i],mid)) {
            appendRoadCell(layout,occupied,col,row,kTownRoads[i].kind);
            terrain=RaidTerrainKind::Asphalt;
            break;
        }
        auto &spans=layout.terrainSpans;
        if (!spans.empty() && spans.back().row==row && spans.back().kind==terrain) ++spans.back().length;
        else spans.push_back({static_cast<std::uint16_t>(row),static_cast<std::uint16_t>(col),1,terrain});
    }
    auto &art=layout.fixedTownArt;
    art.layoutVersion=kFixedHomeTownLayout;

    art.roadCells=layout.roadCells;
    art.roadNetwork.assign(kTownRoads.begin(),kTownRoads.end());
    layout.layoutHash=homeRegionLayoutHash(layout);
    art.layoutHash=layout.layoutHash;
    return layout;
}
} // namespace

Vec2 restorePoliceExterior(Vec2 center,float halfWidth) noexcept
{
    const auto overlaps=[&](const ContentRect &b) {
        return isCollision({{center.x-halfWidth,center.y-26},{2*halfWidth,52}},{b.position,b.size});
    };
    // Main and west wing are strictly inside the old impassable building.
    // Resolve only the new kerbside collisions, not arbitrary street data.
    if (overlaps(stationCar))
        center.y=stationCar.position.y-26;
    for (const auto &foot:stationDetails)
        if (overlaps(foot)) center.y=foot.position.y+foot.size.y+26;
    return center;
}

void updateTownCulvertGeometry(HomeRegionLayout &layout,unsigned clearedStages)
{
    using Kind = RaidOutdoorPropKind;
    struct Obstacle { Kind kind; ContentRect bounds; };
    constexpr std::array obstacles{
        Obstacle{Kind::Truck,{{12330,3310},{140,190}}},
        Obstacle{Kind::Container,{{12320,3540},{120,150}}},
        Obstacle{Kind::RoadBarrier,{{12440,3264},{150,512}}}
    };
    constexpr unsigned firstId=1000;
    for (unsigned i=0;i<obstacles.size();++i) {
        const auto id=firstId+i;
        const auto &obstacle=obstacles[i];
        std::erase_if(layout.props,[id](const auto &prop){return prop.instanceId==id;});
        std::erase(layout.movementBlockers,obstacle.bounds);
        if (i>=clearedStages) {
            layout.props.push_back({id,obstacle.kind,RaidOutdoorPropState::Weathered,obstacle.bounds,0,true});
            layout.movementBlockers.push_back(obstacle.bounds);
        }
    }
}

bool isStationPatrolCar(const RaidOutdoorPropSnapshot &prop) noexcept
{
    return prop.kind == RaidOutdoorPropKind::Car && prop.bounds == stationCar;
}

HomeRegionLayout generateFoundingHomeRegionLayout(
    std::string_view siteDefinitionId, std::string_view plotId, std::uint32_t layoutVersion)
{
    if (layoutVersion==kFixedHomeTownLayout) return generateFixedHomeTown(siteDefinitionId,plotId);
    auto layout = generateHomeRegionLayout(siteDefinitionId);
    layout.layoutVersion = 2U;
    const auto *selected = homePlotDefinition(plotId);
    layout.baseParcel = selected ? selected->bounds : kFoundingCamp;
    layout.districts.back().bounds = layout.baseParcel;
    layout.districts.back().labelPosition = layout.baseParcel.position;
    // Reserve every candidate and its connection before placing authored
    // obstacles. Selection changes only the active parcel, not world props.
    std::erase_if(layout.props, [&](const auto &prop) {
        if (overlapsWithMargin(prop.bounds, kFoundingCamp, 100)) return true;
        for (const auto &plot : homePlotDefinitions())
        {
            if (overlapsWithMargin(prop.bounds, plot.bounds, 100)) return true;
            const ContentRect access{{plot.corePosition.x - 100, 1560}, {200, 1000}};
            if (overlapsWithMargin(prop.bounds, access, 40)) return true;
        }
        return overlapsWithMargin(prop.bounds, {{700,2240},{7100,200}}, 40);
    });
    layout.movementBlockers.clear();
    for (const auto &prop : layout.props)
        if (prop.collidable) layout.movementBlockers.push_back(prop.bounds);
    for (const auto &plot : homePlotDefinitions())
        for (const auto &bounds : plot.fixedBlockers)
        {
            RaidOutdoorPropSnapshot prop{};
            prop.instanceId = 30000U + static_cast<std::uint32_t>(layout.props.size());
            prop.kind = RaidOutdoorPropKind::Warehouse;
            prop.bounds = bounds;
            prop.collidable = true;
            layout.props.push_back(prop);
            layout.movementBlockers.push_back(bounds);
        }
    std::vector<bool> roads(kColumns * kRows, false);
    for (const auto &road : layout.roadCells) roads[road.row*kColumns + road.column] = true;
    for (std::uint32_t row = 28; row <= 30; ++row)
        for (std::uint32_t column = 10; column <= 97; ++column)
            appendRoadCell(layout, roads, column, row, RaidOutdoorRoadKind::Access);
    for (const auto &plot : homePlotDefinitions())
        for (std::uint32_t row = 20; row <= 30; ++row)
            for (std::uint32_t width = 0; width < 2; ++width)
                appendRoadCell(layout, roads,
                    static_cast<std::uint32_t>(plot.corePosition.x / kCellSize) + width,
                    row, RaidOutdoorRoadKind::Access);
    layout.layoutHash = homeRegionLayoutHash(layout);
    return layout;
}

std::uint64_t homeRegionLayoutHash(const HomeRegionLayout &layout) noexcept
{
    std::uint64_t hash{1469598103934665603ULL};
    hashValue(hash, layout.layoutVersion);
    for (const unsigned char character : layout.siteDefinitionId)
        hashValue(hash, character);
    hashFloat(hash, layout.worldSize.x);
    hashFloat(hash, layout.worldSize.y);
    hashFloat(hash, layout.baseParcel.position.x);
    hashFloat(hash, layout.baseParcel.position.y);
    for (const RaidOutdoorRoadCell &road : layout.roadCells)
    {
        hashValue(hash, road.column);
        hashValue(hash, road.row);
        hashValue(hash, static_cast<std::uint8_t>(road.kind));
    }
    for (const RaidOutdoorPropSnapshot &prop : layout.props)
    {
        hashValue(hash, prop.instanceId);
        hashValue(hash, static_cast<std::uint8_t>(prop.kind));
        hashFloat(hash, prop.bounds.position.x);
        hashFloat(hash, prop.bounds.position.y);
        hashFloat(hash, prop.bounds.size.x);
        hashFloat(hash, prop.bounds.size.y);
    }
    for (const auto &road : layout.fixedTownArt.roadNetwork)
    {
        hashValue(hash,road.x1);
        hashValue(hash,road.y1);
        hashValue(hash,road.x2);
        hashValue(hash,road.y2);
        hashValue(hash,static_cast<std::uint8_t>(road.kind));
    }
    return hash;
}

const char *homeRegionDistrictName(HomeRegionDistrictKind kind) noexcept
{
    switch (kind)
    {
    case HomeRegionDistrictKind::Base: return "SAFE BASE PARCEL";
    case HomeRegionDistrictKind::Industrial: return "INDUSTRIAL BLOCK";
    case HomeRegionDistrictKind::Logistics: return "LOGISTICS YARD";
    case HomeRegionDistrictKind::Highway: return "HIGHWAY CORRIDOR";
    case HomeRegionDistrictKind::OpenGround: return "OPEN GROUND";
    case HomeRegionDistrictKind::Greenbelt: return "DRAINAGE GREENBELT";
    case HomeRegionDistrictKind::RoadsideService: return "ROADSIDE SERVICE";
    case HomeRegionDistrictKind::TownField: return "田地";
    case HomeRegionDistrictKind::TownLandmark: return "小镇";
    }
    return "UNKNOWN DISTRICT";
}

std::string_view homeRegionDistrictLabel(const HomeRegionDistrictSnapshot &district) noexcept
{
    return district.displayName.empty() ? homeRegionDistrictName(district.kind) : district.displayName;
}
