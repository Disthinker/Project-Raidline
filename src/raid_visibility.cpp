#include "raid_visibility.h"
#include "item_definition.h"
#include <algorithm>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <limits>
#include <type_traits>

#if defined(_M_X64) || defined(_M_IX86) || defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace
{
constexpr std::size_t kBoundsTriangleGroupSize{32};
constexpr std::size_t kMinimumGroupedTriangles{128};

bool groupedSightEnvironment() noexcept
{
#if (defined(_M_X64) || defined(_M_IX86) || defined(__SSE__)) && FLT_EVAL_METHOD == 0
    return sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
        std::numeric_limits<float>::radix == 2 &&
        std::fegetround() == FE_TONEAREST &&
        (_mm_getcsr() & 0xffc0U) == 0x1f80U;
#else
    return false;
#endif
}

bool finite(Vec2 p) noexcept
{
    return std::isfinite(p.x) && std::isfinite(p.y);
}
float cross(Vec2 a, Vec2 b, Vec2 p) noexcept
{
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}
bool pointInBoundary(const RaidVisibilityProjection &view, Vec2 p) noexcept
{
    for (std::size_t i = 0; i < view.boundary.size(); ++i)
    {
        const auto a = view.boundary[i],
                   b = view.boundary[(i + 1) % view.boundary.size()];
        const auto area = cross(view.observer, a, b);
        if (std::abs(area) < 0.00001F)
            continue;
        const float sign = area > 0 ? 1.0F : -1.0F;
        if (sign * cross(view.observer, a, p) >= -0.0001F &&
            sign * cross(a, b, p) >= -0.0001F &&
            sign * cross(b, view.observer, p) >= -0.0001F)
            return true;
    }
    return false;
}
} // namespace

RaidSightParameters
raidSightParameters(RaidLightEnvironment environment) noexcept
{
    switch (environment)
    {
    case RaidLightEnvironment::DayOutdoor:
        return {180, 1000};
    case RaidLightEnvironment::NightOutdoor:
        return {100, 600};
    case RaidLightEnvironment::WeakIndoor:
        return {110, 500};
    }
    return {};
}

RaidSightParameters raidOpticSightParameters(
    RaidSightParameters ambient,
    RaidLightEnvironment environment,
    WeaponOpticMode optic) noexcept
{
    if (optic == WeaponOpticMode::None)
        return ambient;
    const bool high = optic == WeaponOpticMode::High;
    if (high) ambient.angleDegrees *= 0.65F;
    if (environment == RaidLightEnvironment::DayOutdoor)
        ambient.maximumDistance *= high ? 1.25F : 1.10F;
    return ambient;
}

RaidObservationKey RaidVisibilityProjection::key() const
{
    return {spaceId,         observer,    direction,       angleDegrees,
            maximumDistance, environment, geometryRevision, lightAssetId, lightBatteryId,
            lightAngleDegrees, lightDistance, illuminationKey, smoke};
}

bool RaidVisibilityProjection::hasSameParameters(
    const RaidObservationKey &current) const noexcept
{
    return spaceId == current.spaceId && observer.x == current.observer.x &&
           observer.y == current.observer.y &&
           direction.x == current.direction.x &&
           direction.y == current.direction.y &&
           angleDegrees == current.angleDegrees &&
           maximumDistance == current.maximumDistance &&
           environment == current.environment &&
           geometryRevision == current.geometryRevision && lightAssetId == current.lightAssetId && lightBatteryId == current.lightBatteryId &&
           lightAngleDegrees == current.lightAngleDegrees && lightDistance == current.lightDistance &&
           illuminationKey == current.illumination && smoke == current.smoke;
}

bool RaidVisibilityProjection::matches(
    const RaidObservationKey &current) const noexcept
{
    return hasSameParameters(current) && validGeometry();
}

bool raidSightSegmentIntersectsRectInterior(Vec2 start, Vec2 end,
                                            Rect rect) noexcept
{
    if (!finite(start) || !finite(end) || !finite(rect.position) ||
        !finite(rect.size) || rect.size.x <= 0 || rect.size.y <= 0)
        return true;
    const float lowX = rect.position.x + kRaidSightGeometryEpsilon,
                highX =
                    rect.position.x + rect.size.x - kRaidSightGeometryEpsilon;
    const float lowY = rect.position.y + kRaidSightGeometryEpsilon,
                highY =
                    rect.position.y + rect.size.y - kRaidSightGeometryEpsilon;
    if (lowX >= highX || lowY >= highY)
        return false;
    const Vec2 delta{end.x - start.x, end.y - start.y};
    float enter{}, leave{1};
    const auto axis = [&](float origin, float movement, float low, float high)
    {
        if (std::abs(movement) <= kRaidSightGeometryEpsilon)
            return origin > low && origin < high;
        float first = (low - origin) / movement,
              second = (high - origin) / movement;
        if (first > second)
            std::swap(first, second);
        enter = std::max(enter, first);
        leave = std::min(leave, second);
        return enter <= leave;
    };
    return axis(start.x, delta.x, lowX, highX) &&
           axis(start.y, delta.y, lowY, highY) && leave >= 0 && enter <= 1 &&
           leave - enter > kRaidSightGeometryEpsilon;
}

namespace
{
bool validFanHeader(const RaidVisibilityProjection &view) noexcept
{
    if (view.smoke.count > RaidSmokeSight::kCapacity) return false;
    for (std::size_t i = 0; i < view.smoke.count; ++i)
    {
        const auto &circle = view.smoke.circles[i];
        if (!finite(circle.center) || !std::isfinite(circle.radius) || circle.radius <= 0 ||
            circle.center.x < 0 || circle.center.y < 0 ||
            circle.center.x > view.worldSize.x || circle.center.y > view.worldSize.y)
            return false;
    }
    if (!view.valid || view.geometryRevision == 0 || view.boundary.size() < 3 ||
        !finite(view.observer) || !finite(view.worldSize) || view.worldSize.x <= 0 ||
        view.worldSize.y <= 0 || view.observer.x < 0 || view.observer.y < 0 ||
        view.observer.x > view.worldSize.x || view.observer.y > view.worldSize.y ||
        !finite(view.direction) || !std::isfinite(view.angleDegrees) ||
        !std::isfinite(view.maximumDistance) || view.angleDegrees <= 0 ||
        view.angleDegrees > 360 || view.maximumDistance < 0 ||
        (view.maximumDistance > 0 &&
         (view.angleDegrees > 180 ||
          std::abs(std::hypot(view.direction.x, view.direction.y) - 1) > 0.001F)))
        return false;
    if (!std::isfinite(view.lightAngleDegrees) || !std::isfinite(view.lightDistance) ||
        (view.lightAssetId ? (!view.lightBatteryId || view.lightAngleDegrees <= 0 || view.lightAngleDegrees > 180 || view.lightDistance <= 0 || view.lightDistance > 1500 || view.maximumDistance <= 0) :
                        (view.lightBatteryId != 0 || view.lightAngleDegrees != 0 || view.lightDistance != 0))) return false;
    return true;
}

// Both the public validator and the owned snapshot use this exact edge walk.
// Only the snapshot consumes the validated edges to build its triangles.
template <typename PrepareTriangle>
bool validateFan(const RaidVisibilityProjection &view, PrepareTriangle prepare)
{
    constexpr bool prepareTriangles = !std::is_same_v<PrepareTriangle, std::nullptr_t>;
    const Vec2 observer = view.observer, direction = view.direction,
               worldSize = view.worldSize;
    const float angleDegrees = view.angleDegrees, maximumDistance = view.maximumDistance,
                lightAngleDegrees = view.lightAngleDegrees, lightDistance = view.lightDistance;
    const bool bounded = maximumDistance > 0;
    const bool hasLight = view.lightAssetId != 0;
    const bool checkLightSeams = hasLight && angleDegrees != lightAngleDegrees;
    double area{};
    const float cosLightHalf = std::cos(lightAngleDegrees * 3.14159265358979323846F / 360);
    const float cosHalf =
        std::cos(angleDegrees * 3.14159265358979323846F / 360);
    const float maximumVertexDistanceSquared =
        (maximumDistance + 0.01F) * (maximumDistance + 0.01F);
    const float lightVertexDistanceSquared =
        (lightDistance + 0.01F) * (lightDistance + 0.01F);
    std::array<Vec2, 2> seamRays{};
    if (checkLightSeams)
    {
        const float inner = std::min(angleDegrees, lightAngleDegrees);
        auto *ray = seamRays.data();
        for (float sign : {-1.0F, 1.0F})
        {
            const float theta = inner * sign * 3.14159265358979323846F / 360;
            *ray++ = {direction.x * std::cos(theta) - direction.y * std::sin(theta),
                      direction.x * std::sin(theta) + direction.y * std::cos(theta)};
        }
    }
    const auto *const points = view.boundary.data();
    const auto pointCount = view.boundary.size();
    for (std::size_t i = 0; i < pointCount; ++i)
    {
        const auto p = points[i], q = points[i + 1 == pointCount ? 0 : i + 1];
        if (!finite(p) || p.x < 0 || p.y < 0 || p.x > worldSize.x ||
            p.y > worldSize.y)
            return false;
        const Vec2 firstDelta = bounded || prepareTriangles
            ? Vec2{p.x - observer.x, p.y - observer.y} : Vec2{};
        Vec2 middleDelta{};
        if (bounded)
        {
            // Far-map float coordinates lose several thousandths on
            // translation. Use 0.01-unit linear roundoff for vertices, rather
            // than a fixed squared tolerance whose effective allowance shrinks
            // at long range.
            const float dx = firstDelta.x, dy = firstDelta.y;
            const float squared = dx * dx + dy * dy,
                        dot = dx * direction.x + dy * direction.y;
            if (!(squared <= maximumVertexDistanceSquared && dot >= -0.01F &&
                    (dot + 0.01F) * (dot + 0.01F) >= squared * cosHalf * cosHalf) &&
                !(hasLight && squared <= lightVertexDistanceSquared && dot >= -0.01F &&
                    (dot + 0.01F) * (dot + 0.01F) >= squared * cosLightHalf * cosLightHalf))
                return false;
            if (checkLightSeams)
            {
                // Each angular subsegment must fit its own range. Testing only
                // vertices (or the enclosing angle/range) fills the union's
                // concave notch, including bridges ending exactly on a seam.
                middleDelta = {q.x - p.x, q.y - p.y};
                const auto &edge = middleDelta;
                // Only the two seam rays can add interior cuts. The segment
                // endpoints already have their final order, even if a cut
                // rounds onto an endpoint.
                std::array<float, 4> cuts{};
                std::size_t count = 1;
                auto *const cutData = cuts.data();
                bool radialStep=false;
                const auto *const lastRay = seamRays.data() + seamRays.size();
                for (auto rayCursor = seamRays.data(); rayCursor != lastRay; ++rayCursor)
                {
                    const Vec2 ray = *rayCursor;
                    const double first=static_cast<double>(dx)*ray.y-static_cast<double>(dy)*ray.x;
                    const double last=static_cast<double>(q.x-observer.x)*ray.y-static_cast<double>(q.y-observer.y)*ray.x;
                    // Float translation at far map coordinates has <=0.01
                    // world-unit roundoff; a radial step has zero ideal area.
                    if (std::abs(first)<=0.01 && std::abs(last)<=0.01) { radialStep=true; break; }
                    const double denominator=first-last;
                    if (std::abs(denominator)<0.000001) continue;
                    const double t=first/denominator;
                    if (t>0 && t<1) cutData[count++]=static_cast<float>(t);
                }
                if (!radialStep)
                {
                    if (count == 3 && cutData[2] < cutData[1])
                        std::swap(cutData[1], cutData[2]);
                    cutData[count++] = 1.0F;
                    const float length = std::hypot(edge.x, edge.y);
                    for (std::size_t n=1;n<count;++n)
                    {
                        const float a=cutData[n-1], b=cutData[n];
                        if ((b-a)*length<=0.02F) continue;
                        const float mx=dx+edge.x*(a+b)*0.5F, my=dy+edge.y*(a+b)*0.5F;
                        const float radius=std::hypot(mx,my), forward=mx*direction.x+my*direction.y;
                        const float cap=std::max(forward+0.01F>=radius*cosHalf ? maximumDistance : 0.0F,
                                                 forward+0.01F>=radius*cosLightHalf ? lightDistance : 0.0F);
                        for (float t : {a,b})
                            if (std::hypot(dx+edge.x*t,dy+edge.y*t)>cap+0.02F) return false;
                    }
                }
            }
        }
        area += (static_cast<double>(p.x) - observer.x) * (q.y - observer.y) -
                (static_cast<double>(p.y) - observer.y) * (q.x - observer.x);
        if constexpr (prepareTriangles)
        {
            // Reuse the float subtraction only on platforms that evaluate
            // float expressions at their nominal precision.
            const float triangleArea = FLT_EVAL_METHOD == 0
                ? firstDelta.x * (q.y - observer.y) -
                      firstDelta.y * (q.x - observer.x)
                : cross(observer, p, q);
            if (std::abs(triangleArea) < 0.00001F)
                continue;
            if (!checkLightSeams)
                middleDelta = {q.x - p.x, q.y - p.y};
            prepare(p, q, firstDelta, middleDelta, triangleArea);
        }
    }
    return std::isfinite(area) && area > 0.0001;
}

} // namespace

namespace
{
bool validIllumination(const RaidVisibilityProjection &view) noexcept
{
    if (!view.illumination)
        return true;
    const auto &enhanced = *view.illumination;
    const auto &observer = enhanced.observer;
    if (!enhanced.source || enhanced.key() != view.illuminationKey ||
        observer.illumination || observer.spaceId != view.spaceId ||
        observer.geometryRevision != view.geometryRevision ||
        observer.observer.x != view.observer.x || observer.observer.y != view.observer.y)
        return false;
    const auto &source = enhanced.source->fans.front();
    return source.spaceId == view.spaceId && source.geometryRevision == view.geometryRevision;
}

Vec2 observationCenter(Rect rect) noexcept
{
    return {rect.position.x + rect.size.x * 0.5F,
            rect.position.y + rect.size.y * 0.5F};
}
}

bool RaidVisibilityProjection::validGeometry() const noexcept
{
    return validFanHeader(*this) && validIllumination(*this) && validateFan(*this, nullptr);
}

bool RaidVisibilityProjection::matches(const RaidSpaceDefinitionId &space,
                                       Vec2 position) const noexcept
{
    return validGeometry() && spaceId == space && finite(position) &&
           position.x == observer.x && position.y == observer.y;
}

bool RaidVisibilityProjection::pointVisible(Vec2 p) const noexcept
{
    if (!validGeometry() || !finite(p) || !finite(observer) || p.x < 0 ||
        p.y < 0 || p.x > worldSize.x || p.y > worldSize.y)
        return false;
    return !smoke.blocks(observer, p) && (pointInBoundary(*this, p) || (illumination && illumination->pointVisible(p)));
}

std::vector<Vec2> clipRaidVisibilityTriangle(Vec2 a, Vec2 b, Vec2 c, Rect rect)
{
    std::vector<Vec2> points{a, b, c};
    if (!finite(rect.position) || !finite(rect.size) || rect.size.x <= 0 ||
        rect.size.y <= 0)
        return {};
    const float bounds[4]{rect.position.x, rect.position.x + rect.size.x,
                          rect.position.y, rect.position.y + rect.size.y};
    for (int edge = 0; edge < 4 && !points.empty(); ++edge)
    {
        std::vector<Vec2> next;
        const auto value = [edge](Vec2 p) { return edge < 2 ? p.x : p.y; };
        const auto inside = [&](Vec2 p)
        {
            return edge % 2 == 0 ? value(p) >= bounds[edge]
                                 : value(p) <= bounds[edge];
        };
        Vec2 previous = points.back();
        bool wasInside = inside(previous);
        for (Vec2 p : points)
        {
            const bool isInside = inside(p);
            if (isInside != wasInside)
            {
                const float t = (bounds[edge] - value(previous)) /
                                (value(p) - value(previous));
                next.push_back({previous.x + t * (p.x - previous.x),
                                previous.y + t * (p.y - previous.y)});
            }
            if (isInside)
                next.push_back(p);
            previous = p;
            wasInside = isInside;
        }
        points = std::move(next);
    }
    return points;
}

bool RaidVisibilityProjection::boundsVisible(Rect rect) const
{
    if (!finite(rect.position) || !finite(rect.size) || rect.size.x <= 0 ||
        rect.size.y <= 0)
        return false;
    if (smoke.count && smoke.blocks(observer, observationCenter(rect))) return false;
    if (illumination && illumination->pointVisible(observationCenter(rect)) &&
        validGeometry())
        return true;
    if (maximumDistance > 0 && finite(observer) && finite(direction) &&
        std::isfinite(angleDegrees))
    {
        const float x = std::clamp(observer.x, rect.position.x,
                                   rect.position.x + rect.size.x) -
                        observer.x;
        const float y = std::clamp(observer.y, rect.position.y,
                                   rect.position.y + rect.size.y) -
                        observer.y;
        if (x * x + y * y > std::max(maximumDistance, lightDistance) * std::max(maximumDistance, lightDistance))
            return false;
        const float half = std::max(angleDegrees, lightAngleDegrees) * 3.14159265358979323846F / 360;
        const float c = std::cos(half), s = std::sin(half);
        const Vec2 left{direction.x * c + direction.y * s,
                        direction.y * c - direction.x * s};
        const Vec2 right{direction.x * c - direction.y * s,
                         direction.y * c + direction.x * s};
        const Vec2 center{rect.position.x + rect.size.x / 2 - observer.x,
                          rect.position.y + rect.size.y / 2 - observer.y};
        const auto extent = [&](Vec2 d)
        {
            return std::abs(d.x) * rect.size.y / 2 +
                   std::abs(d.y) * rect.size.x / 2;
        };
        if (left.x * center.y - left.y * center.x + extent(left) < -0.0001F ||
            right.x * center.y - right.y * center.x - extent(right) > 0.0001F)
            return false;
    }
    if (!validGeometry())
        return false;
    const float dx = std::min(kRaidSightGeometryEpsilon, rect.size.x * 0.1F);
    const float dy = std::min(kRaidSightGeometryEpsilon, rect.size.y * 0.1F);
    const float left = rect.position.x + dx,
                right = rect.position.x + rect.size.x - dx;
    const float top = rect.position.y + dy,
                bottom = rect.position.y + rect.size.y - dy;
    const Vec2 center{(left + right) / 2, (top + bottom) / 2};
    const float hx = (right - left) / 2, hy = (bottom - top) / 2;
    // Triangle/rectangle separating axes handle tiny exposed slivers without
    // repeated whole-polygon validation, five point scans, or allocations.
    for (std::size_t i = 0; i < boundary.size(); ++i)
    {
        const auto p = boundary[i], q = boundary[(i + 1) % boundary.size()];
        const auto area = cross(observer, p, q);
        if (std::abs(area) < 0.00001F ||
            std::max({observer.x, p.x, q.x}) < left ||
            std::min({observer.x, p.x, q.x}) > right ||
            std::max({observer.y, p.y, q.y}) < top ||
            std::min({observer.y, p.y, q.y}) > bottom)
            continue;
        const float sign = area > 0 ? 1.0F : -1.0F;
        const auto overlaps = [&](Vec2 a, Vec2 b)
        {
            return sign * cross(a, b, center) + std::abs(b.x - a.x) * hy +
                       std::abs(b.y - a.y) * hx >=
                   -0.0001F;
        };
        if (overlaps(observer, p) && overlaps(p, q) && overlaps(q, observer))
            return true;
    }
    return false;
}

bool RaidVisibilityBoundsQuery::Edge::overlaps(Vec2 center, float hx, float hy,
                                               float sign) const noexcept
{
    return sign * (delta.x * (center.y - origin.y) -
                   delta.y * (center.x - origin.x)) +
               absoluteX * hy + absoluteY * hx >=
           -0.0001F;
}

RaidVisibilityBoundsQuery::RaidVisibilityBoundsQuery(
    const RaidVisibilityProjection &view)
{
    if (!validFanHeader(view) || !validIllumination(view))
        return;
    const Vec2 observer = view.observer;
    const auto pointCount = view.boundary.size();
    // One triangle at most per edge. Fill live contiguous slots without
    // a vector growth check per sample; drop skipped edges afterwards.
    triangles_.assign(pointCount, Triangle{});
    auto *const prepared = triangles_.data();
    const bool prepareGroups = pointCount >= kMinimumGroupedTriangles &&
        groupedSightEnvironment();
    if (prepareGroups)
        triangleGroups_.reserve((pointCount - 1) / kBoundsTriangleGroupSize + 1);
    TriangleGroup group{};
    std::size_t triangleCount{}, groupCount{};
    const auto prepareTriangle = [&](Vec2 p, Vec2 q, Vec2 firstDelta,
                                      Vec2 middleDelta, float area)
    {
        Vec2 minimum = observer, maximum = observer;
        if (p.x < minimum.x) minimum.x = p.x;
        if (q.x < minimum.x) minimum.x = q.x;
        if (p.y < minimum.y) minimum.y = p.y;
        if (q.y < minimum.y) minimum.y = q.y;
        if (maximum.x < p.x) maximum.x = p.x;
        if (maximum.x < q.x) maximum.x = q.x;
        if (maximum.y < p.y) maximum.y = p.y;
        if (maximum.y < q.y) maximum.y = q.y;
        const Vec2 lastDelta{observer.x - q.x, observer.y - q.y};
        prepared[triangleCount] = Triangle{minimum, maximum,
            area > 0 ? 1.0F : -1.0F,
            std::array<Edge, 3>{
             Edge{observer, firstDelta, std::abs(firstDelta.x), std::abs(firstDelta.y)},
             Edge{p, middleDelta, std::abs(middleDelta.x), std::abs(middleDelta.y)},
             Edge{q, lastDelta, std::abs(lastDelta.x), std::abs(lastDelta.y)}}};
        if (prepareGroups)
        {
            if (groupCount == 0)
                group = {minimum, maximum, triangleCount, triangleCount + 1};
            else
            {
                // These select original finite Triangle bounds. No geometric
                // formula, angular approximation or new rounding is involved.
                if (minimum.x < group.minimum.x) group.minimum.x = minimum.x;
                if (minimum.y < group.minimum.y) group.minimum.y = minimum.y;
                if (group.maximum.x < maximum.x) group.maximum.x = maximum.x;
                if (group.maximum.y < maximum.y) group.maximum.y = maximum.y;
                group.end = triangleCount + 1;
            }
            if (++groupCount == kBoundsTriangleGroupSize)
            {
                triangleGroups_.push_back(group);
                groupCount = 0;
            }
        }
        ++triangleCount;
    };
    if (!validateFan(view, prepareTriangle))
    {
        // Invalid input may fail at the last edge or at the signed-area test.
        // Release any partially prepared data while the query is still invalid.
        std::vector<Triangle>{}.swap(triangles_);
        std::vector<TriangleGroup>{}.swap(triangleGroups_);
        return;
    }
    triangles_.resize(triangleCount);
    if (groupCount != 0)
        triangleGroups_.push_back(group);
    if (triangleCount < kMinimumGroupedTriangles)
        triangleGroups_.clear();
    bounded_ = view.maximumDistance > 0;
    observer_ = view.observer;
    const float maximum = std::max(view.maximumDistance, view.lightDistance);
    maximumDistanceSquared_ = maximum * maximum;
    const float half = std::max(view.angleDegrees, view.lightAngleDegrees) * 3.14159265358979323846F / 360;
    const float c = std::cos(half), s = std::sin(half);
    leftDirection_ = {view.direction.x * c + view.direction.y * s,
                      view.direction.y * c - view.direction.x * s};
    rightDirection_ = {view.direction.x * c - view.direction.y * s,
                       view.direction.y * c + view.direction.x * s};
    valid_ = true;
    illumination_ = view.illumination;
    smoke_ = view.smoke;
}

bool RaidVisibilityBoundsQuery::boundsVisible(Rect rect) const noexcept
{
    if (smoke_.count && smoke_.blocks(observer_, observationCenter(rect))) return false;
    return ordinaryBoundsVisible(rect) ||
        (illumination_ && finite(rect.position) && finite(rect.size) &&
            rect.size.x > 0 && rect.size.y > 0 &&
            illumination_->pointVisible(observationCenter(rect)));
}

bool RaidVisibilityBoundsQuery::ordinaryBoundsVisible(Rect rect) const noexcept
{
    if (!valid_ || !finite(rect.position) || !finite(rect.size) ||
        rect.size.x <= 0 || rect.size.y <= 0)
        return false;
    if (bounded_)
    {
        const float x = std::clamp(observer_.x, rect.position.x,
                                   rect.position.x + rect.size.x) -
                        observer_.x;
        const float y = std::clamp(observer_.y, rect.position.y,
                                   rect.position.y + rect.size.y) -
                        observer_.y;
        if (x * x + y * y > maximumDistanceSquared_)
            return false;
        const Vec2 center{rect.position.x + rect.size.x / 2 - observer_.x,
                          rect.position.y + rect.size.y / 2 - observer_.y};
        const auto extent = [&](Vec2 d)
        {
            return std::abs(d.x) * rect.size.y / 2 +
                   std::abs(d.y) * rect.size.x / 2;
        };
        if (leftDirection_.x * center.y - leftDirection_.y * center.x +
                    extent(leftDirection_) <
                -0.0001F ||
            rightDirection_.x * center.y - rightDirection_.y * center.x -
                    extent(rightDirection_) >
                0.0001F)
            return false;
    }
    const float dx = std::min(kRaidSightGeometryEpsilon, rect.size.x * 0.1F);
    const float dy = std::min(kRaidSightGeometryEpsilon, rect.size.y * 0.1F);
    const float left = rect.position.x + dx,
                right = rect.position.x + rect.size.x - dx;
    const float top = rect.position.y + dy,
                bottom = rect.position.y + rect.size.y - dy;
    const Vec2 center{(left + right) / 2, (top + bottom) / 2};
    const float hx = (right - left) / 2, hy = (bottom - top) / 2;
    if (!triangleGroups_.empty() && groupedSightEnvironment() &&
        std::isfinite(left) && std::isfinite(right) && std::isfinite(top) &&
        std::isfinite(bottom) && finite(center) && std::isfinite(hx) && std::isfinite(hy))
    {
        const auto *const triangles = triangles_.data();
        const auto *const groupEnd = triangleGroups_.data() + triangleGroups_.size();
        for (auto groupCursor = triangleGroups_.data(); groupCursor != groupEnd; ++groupCursor)
        {
            const auto &group = *groupCursor;
            // A group reject implies this exact old AABB test rejects every
            // member. Survivors still execute all original predicates in order.
            if (group.maximum.x < left || group.minimum.x > right ||
                group.maximum.y < top || group.minimum.y > bottom)
                continue;
            const auto *const end = triangles + group.end;
            for (auto cursor = triangles + group.first; cursor != end; ++cursor)
            {
                const auto &triangle = *cursor;
                if (triangle.maximum.x < left || triangle.minimum.x > right ||
                    triangle.maximum.y < top || triangle.minimum.y > bottom)
                    continue;
                const auto *const edges = triangle.edges.data();
                if (edges[0].overlaps(center, hx, hy, triangle.sign) &&
                    edges[1].overlaps(center, hx, hy, triangle.sign) &&
                    edges[2].overlaps(center, hx, hy, triangle.sign))
                    return true;
            }
        }
        return false;
    }
    const auto *const lastTriangle = triangles_.data() + triangles_.size();
    for (auto triangleCursor = triangles_.data(); triangleCursor != lastTriangle; ++triangleCursor)
    {
        const auto &triangle = *triangleCursor;
        if (triangle.maximum.x < left || triangle.minimum.x > right ||
            triangle.maximum.y < top || triangle.minimum.y > bottom)
            continue;
        const auto *const edges = triangle.edges.data();
        if (edges[0].overlaps(center, hx, hy, triangle.sign) &&
            edges[1].overlaps(center, hx, hy, triangle.sign) &&
            edges[2].overlaps(center, hx, hy, triangle.sign))
            return true;
    }
    return false;
}

bool RaidVisibilityBoundsQuery::pointVisible(Vec2 point) const noexcept
{
    if (!valid_ || !finite(point) || smoke_.blocks(observer_, point) || triangles_.empty())
        return false;
    const auto contains = [point](Vec2 minimum, Vec2 maximum) {
        return point.x >= minimum.x && point.x <= maximum.x &&
            point.y >= minimum.y && point.y <= maximum.y;
    };
    const auto inTriangle = [&](const Triangle &triangle) {
        return contains(triangle.minimum, triangle.maximum) &&
            triangle.edges[0].overlaps(point, 0, 0, triangle.sign) &&
            triangle.edges[1].overlaps(point, 0, 0, triangle.sign) &&
            triangle.edges[2].overlaps(point, 0, 0, triangle.sign);
    };
    const auto *const triangles = triangles_.data();
    if (!triangleGroups_.empty())
    {
        const auto *const end = triangleGroups_.data() + triangleGroups_.size();
        for (auto group = triangleGroups_.data(); group != end; ++group)
            if (contains(group->minimum, group->maximum) &&
                std::any_of(triangles + group->first, triangles + group->end, inTriangle))
                return true;
        return false;
    }
    return std::any_of(triangles, triangles + triangles_.size(), inTriangle);
}

RaidIlluminatedObservation::RaidIlluminatedObservation(
    RaidVisibilityProjection extendedObserver, RaidIlluminationObservationKey light)
    : observer(std::move(extendedObserver)), source(light.source),
      key_(std::move(light)), observerQuery_(observer)
{
}

bool RaidIlluminatedObservation::pointVisible(Vec2 point) const noexcept
{
    if (!source || !finite(point) || !key_.insideLens(point))
        return false;
    const auto &light = source->fans.front();
    const Vec2 fromLight{point.x - light.observer.x, point.y - light.observer.y};
    if (fromLight.x * fromLight.x + fromLight.y * fromLight.y >
        light.maximumDistance * light.maximumDistance)
        return false;
    return observerQuery_.pointVisible(point) &&
        (source->queries[0].pointVisible(point) || source->queries[1].pointVisible(point));
}
