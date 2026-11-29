#include "raid_urban_wildlife_habitat.h"

#include "stable_random.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace
{
constexpr float kMinimumSiteDistance = 1000.0F;
constexpr float kInitialThreatDistance = 650.0F;
constexpr int kSectorsX = 6;
constexpr int kSectorsY = 4;
constexpr std::uint64_t kWildlifeStream = 0x7572622d62697264ULL;

float squared(Vec2 a, Vec2 b) noexcept
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx * dx + dy * dy;
}

ContentRect expanded(ContentRect rect, float x, float y) noexcept
{
    return {{rect.position.x - x, rect.position.y - y},
            {rect.size.x + 2.0F * x, rect.size.y + 2.0F * y}};
}

Vec2 center(ContentRect rect) noexcept
{
    return {rect.position.x + rect.size.x * 0.5F, rect.position.y + rect.size.y * 0.5F};
}

struct GroundCell
{
    int steps{-1};
    bool walkingBlocked{};
    bool siteReserved{};
    bool road{};
    bool nearLandmark{};
    bool artRoadShoulder{};
};

class HabitatGrid
{
public:
    HabitatGrid(ContentRect bounds, int columns, int rows, const RaidGeneratedMapLayout &layout, Vec2 spawn)
        : bounds_{bounds}, columns_{columns}, rows_{rows},
          width_{bounds.size.x / columns}, height_{bounds.size.y / rows},
          cells_(static_cast<std::size_t>(columns) * rows), hasArtRoads_{!layout.roadNetwork.empty()}
    {
        for (const auto &obstacle : layout.ballisticBlockers)
        {
            // A player's body must fit between successive navigation centers.
            visit(expanded(obstacle, width_ * 0.5F + 16, height_ * 0.5F + 16),
                  [&](int i) { cells_[i].walkingBlocked = true; });
            reserve(obstacle, 56);
        }
        for (const auto &span : layout.terrainSpans)
        {
            if (span.row >= rows_ || span.firstColumn >= columns_) continue;
            if (span.kind != RaidTerrainKind::Puddle && span.kind != RaidTerrainKind::Asphalt) continue;
            const int end = std::min<int>(columns_, span.firstColumn + span.length);
            for (int col = span.firstColumn; col < end; ++col)
                cells_[index(col, span.row)].siteReserved = true;
        }
        for (const auto &road : layout.roadCells)
            if (valid(road.column, road.row)) cells_[index(road.column, road.row)].road = true;
        // The visible road atlas has its own 64-pixel lattice. The older
        // navigation cells alone do not describe a 512-wide primary lane
        // or its junction apron. Reserve the whole pecking/hopping footprint.
        for (const auto &edge : layout.roadNetwork)
        {
            const int half = raidRoadHalfWidthTiles(edge.kind);
            const ContentRect pavement{
                {bounds.position.x + (edge.x1 - half) * 64.0F, bounds.position.y + (edge.y1 - half) * 64.0F},
                {(edge.x2 - edge.x1 + 2 * half) * 64.0F, (edge.y2 - edge.y1 + 2 * half) * 64.0F}};
            visit(expanded(pavement, 48.0F + width_, 32.0F + height_),
                  [&](int i) { cells_[i].artRoadShoulder = true; });
            visit(pavement, [&](int i) { cells_[i].road = true; });
            reserve(pavement, 0);
        }
        for (const auto &prop : layout.props) reserve(prop.bounds, 56);
        for (const auto &anchor : layout.anchorPlacements) reserve(anchor.bounds, 112);
        for (const auto &resource : layout.resourcePoints) reserve(resource.bounds, 112);
        for (const auto &landmark : layout.landmarks)
        {
            visit(expanded(landmark.bounds, 480, 480), [&](int i) { cells_[i].nearLandmark = true; });
            reserve(landmark.bounds, 64);
            for (const auto &structure : landmark.structures) reserve(structure, 64);
        }
        flood(indexAt(spawn));
    }

    [[nodiscard]] Vec2 point(int i) const
    {
        return {bounds_.position.x + (i % columns_ + 0.5F) * width_,
                bounds_.position.y + (i / columns_ + 0.5F) * height_};
    }

    [[nodiscard]] int indexAt(Vec2 point) const
    {
        return index(std::clamp(static_cast<int>((point.x - bounds_.position.x) / width_), 0, columns_ - 1),
                     std::clamp(static_cast<int>((point.y - bounds_.position.y) / height_), 0, rows_ - 1));
    }

    template <class F>
    void visit(ContentRect rect, F callback) const
    {
        const int x0 = std::max(0, static_cast<int>(std::ceil((rect.position.x - bounds_.position.x) / width_ - 0.5F)));
        const int y0 = std::max(0, static_cast<int>(std::ceil((rect.position.y - bounds_.position.y) / height_ - 0.5F)));
        const int x1 = std::min(columns_ - 1, static_cast<int>(std::floor((rect.position.x + rect.size.x - bounds_.position.x) / width_ - 0.5F)));
        const int y1 = std::min(rows_ - 1, static_cast<int>(std::floor((rect.position.y + rect.size.y - bounds_.position.y) / height_ - 0.5F)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                callback(index(x, y));
    }

    void reserve(ContentRect rect, float margin)
    {
        visit(expanded(rect, 48.0F + margin, 32.0F + margin),
              [&](int i) { cells_[i].siteReserved = true; });
    }

    void avoidThreat(Vec2 threat)
    {
        visit(expanded({threat, {}}, kInitialThreatDistance, kInitialThreatDistance), [&](int i) {
            if (squared(point(i), threat) < kInitialThreatDistance * kInitialThreatDistance)
                cells_[i].siteReserved = true;
        });
    }

    [[nodiscard]] bool safe(int i) const
    {
        return cells_[i].steps >= 0 && !cells_[i].siteReserved && !cells_[i].road &&
               i % columns_ > 0 && i % columns_ < columns_ - 1 && i / columns_ > 0 && i / columns_ < rows_ - 1;
    }

    [[nodiscard]] bool roadside(int i) const
    {
        // At some 64/80 alignments the first unpaved center is too close to
        // fit the birds. Prefer the first *safe* ring outside the art edge.
        if (hasArtRoads_) return cells_[i].artRoadShoulder;
        // Legacy snapshots without art segments use navigation-road neighbors.
        return cells_[i - 1].road || cells_[i + 1].road ||
               cells_[i - columns_].road || cells_[i + columns_].road;
    }

    [[nodiscard]] bool preferred(int i) const { return roadside(i) || cells_[i].nearLandmark; }
    [[nodiscard]] int size() const { return static_cast<int>(cells_.size()); }
    [[nodiscard]] int sector(int i) const
    {
        return ((i / columns_) * kSectorsY / rows_) * kSectorsX + (i % columns_) * kSectorsX / columns_;
    }

    [[nodiscard]] bool clear(Vec2 from, Vec2 to) const
    {
        const float distanceCells = std::max(std::abs(to.x - from.x) / width_, std::abs(to.y - from.y) / height_);
        const int count = std::max(1, static_cast<int>(std::ceil(distanceCells * 2)));
        for (int s = 0; s <= count; ++s)
        {
            const float t = static_cast<float>(s) / count;
            if (cells_[indexAt({std::lerp(from.x, to.x, t), std::lerp(from.y, to.y, t)})].walkingBlocked)
                return false;
        }
        return true;
    }

    [[nodiscard]] std::vector<Vec2> route(Vec2 from, Vec2 goal) const
    {
        // A socket can be beside a prop. Use an accessible approach in the
        // immediate vicinity, never a nominal destination on the far side of a wall.
        int end = -1;
        float nearest = std::numeric_limits<float>::max();
        visit(expanded({goal, {}}, 3 * width_, 3 * height_), [&](int i) {
            const float distance = squared(point(i), goal);
            if (cells_[i].steps >= 0 && distance < nearest) { nearest = distance; end = i; }
        });
        std::vector<Vec2> result;
        if (end < 0) return result;
        const Vec2 finish = point(end);
        for (int i = end;;)
        {
            result.push_back(point(i));
            if (cells_[i].steps == 0) break;
            int best = i;
            float bestDeviation = std::numeric_limits<float>::max();
            const int x = i % columns_, y = i / columns_;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if (!valid(x + dx, y + dy)) continue;
                    const int neighbor = index(x + dx, y + dy);
                    const int steps = cells_[neighbor].steps;
                    if (steps < 0 || steps >= cells_[i].steps || steps > cells_[best].steps) continue;
                    if (dx && dy && (cells_[index(x + dx, y)].walkingBlocked ||
                                     cells_[index(x, y + dy)].walkingBlocked)) continue;
                    const Vec2 n = point(neighbor);
                    const float deviation = std::abs((finish.x - from.x) * (n.y - from.y) -
                                                     (finish.y - from.y) * (n.x - from.x));
                    if (steps < cells_[best].steps || deviation < bestDeviation)
                    {
                        best = neighbor;
                        bestDeviation = deviation;
                    }
                }
            if (best == i) return {}; // defensive: every reached cell has a predecessor
            i = best;
        }
        std::reverse(result.begin(), result.end());
        return result;
    }

private:
    ContentRect bounds_;
    int columns_, rows_;
    float width_, height_;
    std::vector<GroundCell> cells_;
    bool hasArtRoads_;

    [[nodiscard]] bool valid(int x, int y) const { return x >= 0 && y >= 0 && x < columns_ && y < rows_; }
    [[nodiscard]] int index(int x, int y) const { return y * columns_ + x; }

    void flood(int start)
    {
        // Four-way flood matches the outdoor generation grid. Route extraction
        // additionally joins unobstructed diagonals without cutting corners.
        std::vector<int> queue{start};
        queue.reserve(cells_.size());
        cells_[start].steps = 0;
        for (std::size_t head{}; head < queue.size(); ++head)
        {
            const int i = queue[head], x = i % columns_, y = i / columns_;
            const auto push = [&](int next) {
                if (!cells_[next].walkingBlocked && cells_[next].steps < 0)
                {
                    cells_[next].steps = cells_[i].steps + 1;
                    queue.push_back(next);
                }
            };
            if (x > 0) push(i - 1);
            if (x + 1 < columns_) push(i + 1);
            if (y > 0) push(i - columns_);
            if (y + 1 < rows_) push(i + columns_);
        }
    }
};

bool validGrid(ContentRect bounds, std::uint32_t columns, std::uint32_t rows)
{
    return std::isfinite(bounds.size.x) && std::isfinite(bounds.size.y) && bounds.size.x > 0 && bounds.size.y > 0 &&
        columns && rows && static_cast<std::uint64_t>(columns) * rows <= std::numeric_limits<int>::max();
}

RaidWildlifeApproachRoutes approaches(const HabitatGrid &grid, Vec2 spawn, ContentRect extraction,
                                      const RaidGeneratedMapLayout &layout)
{
    RaidWildlifeApproachRoutes routes;
    std::vector<Vec2> sockets;
    for (const auto &landmark : layout.landmarks)
        sockets.insert(sockets.end(), landmark.roadSockets.begin(), landmark.roadSockets.end());
    std::stable_sort(sockets.begin(), sockets.end(), [&](Vec2 a, Vec2 b) { return squared(spawn,a) < squared(spawn,b); });
    for (Vec2 socket : sockets)
    {
        routes.landmark = grid.route(spawn, socket);
        if (!routes.landmark.empty()) break;
    }
    routes.extraction = grid.route(spawn, center(extraction));
    return routes;
}

std::uint64_t habitatId(std::uint64_t seed, std::uint64_t layoutHash, unsigned cell)
{
    // Bijective mixing of a cell index under a fixed map identity.
    auto value = seed ^ std::rotl(layoutHash, 17) ^ (0x9e3779b97f4a7c15ULL * (cell + 1ULL));
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value == 0 ? 1ULL : value;
}

bool separate(const std::vector<int> &sites, const HabitatGrid &grid, int candidate)
{
    return std::none_of(sites.begin(), sites.end(), [&](int existing) {
        return squared(grid.point(existing), grid.point(candidate)) < kMinimumSiteDistance * kMinimumSiteDistance;
    });
}

void populateApproach(const HabitatGrid &grid, const std::vector<Vec2> &route,
                      std::vector<int> &sites, Pcg32 &random)
{
    // Keep the bird on natural ground, close enough to the route to be
    // visible ahead while still outside its 152-unit fright radius.
    if (route.empty()) return;
    const float jitter = static_cast<float>(random.bounded(161));
    float nextDistance = 700 + jitter;
    float traveled{};
    unsigned added{};
    for (std::size_t step = 1; step < route.size() && added < 5; ++step)
    {
        traveled += std::sqrt(squared(route[step], route[step - 1]));
        if (traveled < nextDistance) continue;
        // Walk back to a nearby observation point along this same approach.
        std::size_t observation = step;
        while (observation && squared(route[observation], route[step]) < 330.0F * 330.0F)
            --observation;
        const auto from = route[observation], at = route[step];
        const auto next = route[std::min(observation + 1, step)];
        const Vec2 look{next.x - from.x, next.y - from.y};
        int best = -1;
        float bestScore = std::numeric_limits<float>::max();
        grid.visit(expanded({at, {}}, 220, 220), [&](int cell) {
            if (!grid.safe(cell)) return;
            const auto ground = grid.point(cell);
            const Vec2 offset{ground.x - from.x, ground.y - from.y};
            const float length2 = squared(from, ground);
            const float dot = offset.x * look.x + offset.y * look.y;
            if (length2 < 235.0F * 235.0F || length2 > 455.0F * 455.0F || dot <= 0 ||
                dot * dot < 0.65F * length2 * (look.x * look.x + look.y * look.y)) return;
            const float score = squared(at, ground) + (grid.roadside(cell) ? 0 : 90.0F * 90.0F);
            if (score < bestScore && separate(sites, grid, cell) && grid.clear(from, ground))
            {
                bestScore = score;
                best = cell;
            }
        });
        if (best >= 0)
        {
            sites.push_back(best);
            ++added;
            nextDistance = traveled + 1100 + random.bounded(401);
        }
    }
}
} // namespace

RaidWildlifeApproachRoutes raidWildlifeApproachRoutes(
    ContentRect bounds, Vec2 spawn, ContentRect extraction, const RaidGeneratedMapLayout &layout,
    std::uint32_t columns, std::uint32_t rows)
{
    if (!validGrid(bounds, columns, rows)) return {};
    return approaches(HabitatGrid{bounds, static_cast<int>(columns), static_cast<int>(rows), layout, spawn},
                      spawn, extraction, layout);
}

std::vector<RaidUrbanWildlifeHabitat> chooseRaidUrbanWildlifeHabitats(
    std::uint64_t seed, ContentRect bounds, Vec2 spawn, ContentRect extraction,
    const RaidGeneratedMapLayout &layout, std::uint32_t columns, std::uint32_t rows,
    std::span<const Vec2> initialThreats)
{
    if (layout.roadCells.empty() || !validGrid(bounds, columns, rows)) return {};
    HabitatGrid grid{bounds, static_cast<int>(columns), static_cast<int>(rows), layout, spawn};
    grid.reserve(extraction, 320);
    for (const auto &threat : initialThreats) grid.avoidThreat(threat);
    grid.avoidThreat(spawn);
    const auto routes = approaches(grid, spawn, extraction, layout);
    Pcg32 random{seed ^ layout.layoutHash, kWildlifeStream};
    const unsigned desired = 24U + random.bounded(9);
    std::vector<int> sites;
    sites.reserve(desired);
    populateApproach(grid, routes.landmark, sites, random);
    populateApproach(grid, routes.extraction, sites, random);

    // Distribute the remaining sites across the whole map; random order is
    // local to wildlife and therefore cannot change loot or combat RNG.
    std::array<std::vector<int>, kSectorsX * kSectorsY> sectors;
    for (int i = 0; i < grid.size(); ++i)
        if (grid.safe(i)) sectors[grid.sector(i)].push_back(i);
    std::array<int, kSectorsX * kSectorsY> occupancy{};
    for (int i : sites) ++occupancy[grid.sector(i)];
    for (auto &candidates : sectors)
    {
        for (std::size_t n = candidates.size(); n > 1; --n)
            std::swap(candidates[n - 1], candidates[random.bounded(static_cast<std::uint32_t>(n))]);
        std::stable_partition(candidates.begin(), candidates.end(), [&](int i) { return grid.preferred(i); });
    }
    std::array<std::size_t, kSectorsX * kSectorsY> cursor{};
    const unsigned firstSector = random.bounded(static_cast<std::uint32_t>(sectors.size()));
    for (int density = 1; density <= static_cast<int>(desired) && sites.size() < desired; ++density)
    {
        for (std::size_t offset = 0; offset < sectors.size() && sites.size() < desired; ++offset)
        {
            const auto s = (firstSector + offset) % sectors.size();
            auto &n = cursor[s];
            while (occupancy[s] < density && n < sectors[s].size() && sites.size() < desired)
            {
                const int cell = sectors[s][n++];
                if (!separate(sites, grid, cell)) continue;
                sites.push_back(cell);
                ++occupancy[s];
            }
        }
    }

    std::vector<RaidUrbanWildlifeHabitat> result;
    result.reserve(sites.size());
    const unsigned pairParity = random.bounded(2);
    for (int cell : sites)
    {
        const unsigned count = 1U + ((static_cast<unsigned>(result.size()) + pairParity) % 2U);
        const auto crows = random.bounded(count + 1U);
        result.push_back({habitatId(seed, layout.layoutHash, static_cast<unsigned>(cell)), grid.point(cell),
                          random.bounded(2) != 0, static_cast<std::uint8_t>(crows),
                          static_cast<std::uint8_t>(count - crows)});
    }
    return result;
}
