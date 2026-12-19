#include "ui_weapon_flashlight.h"
#include "ui_raid_visibility_v6.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace
{
// The accepted workbench calibrates one raised emitter in a 292-unit space.
// Only the uniform conversion to the equipped device's world reach is game-specific.
constexpr float range = 292.f;
constexpr float height = .08f * range;
constexpr float rad = std::numbers::pi_v<float> / 180.f;
constexpr float coreX = .08748866f;  // tan(5 degrees)
constexpr float coreY = .05240778f;  // tan(3 degrees)
constexpr float spillX = .48773259f; // tan(26 degrees)
float square(float x)
{
    return x * x;
}
float dot(Vec2 a, Vec2 b)
{
    return a.x * b.x + a.y * b.y;
}
Vec2 at(Vec2 origin, Vec2 direction, float t)
{
    return {origin.x + direction.x * t, origin.y + direction.y * t};
}
bool same(Vec2 a, Vec2 b)
{
    return a.x == b.x && a.y == b.y;
}
float smooth(float start, float end, float d)
{
    const float u = std::clamp((d - start) / (end - start), 0.f, 1.f);
    return u * u * (3.f - 2.f * u);
}

struct Pitch
{
    float horizontal{}, down{};
};
Pitch pitch(float distance)
{
    const float inv = 1.f / std::hypot(distance, height);
    return {distance * inv, height * inv};
}
float attenuation(float d2, float incidence)
{
    if (d2 >= square(range) || incidence <= 0.f)
        return 0.f;
    const float window = 1.f - square(d2 / square(range));
    return square(window) * std::pow(square(.42f * range) / std::max(d2, square(.035f * range)), .439f) *
           std::pow(incidence, .6005f);
}
float coreLobe(float u, float v)
{
    const float a = u / coreX, b = v / (coreY * (v < 0 ? 1.65f : 1.f));
    const float x = a + .025f * (b * .48f + b * b * .5f);
    const float y = b + .025f * (a * a * .52f - a * .39f);
    const float primary = std::max(0.f, 1.f - x * x - y * y);
    const float shoulderV = v / (coreY * (v < 0 ? 6.4f : 1.65f));
    const float shoulder = std::max(0.f, 1.f - a * a * .49f - shoulderV * shoulderV);
    return .87f * square(primary) + .13f * square(shoulder);
}
struct Peak
{
    float position, axis;
};
// Inverse of the accepted v5 reference's ground peak scan. Kept at build
// time because light-profile parameters are fixed. Linear interpolation of
// these knots differs from the full 213-axis scan by <0.20 reference units.
constexpr std::array<Peak, 36> calibratedPeaks{
    {{0, 0},           {32.6921f, 33},   {57.6951f, 59},   {79.6501f, 83},   {90.1007f, 95},
     {100.1166f, 107}, {108.0939f, 117}, {115.6985f, 127}, {124.3011f, 139}, {129.7011f, 147},
     {136.0660f, 157}, {141.9969f, 167}, {147.4975f, 177}, {152.5925f, 187}, {158.2048f, 199},
     {162.4779f, 209}, {167.9208f, 223}, {171.4469f, 233}, {175.9549f, 247}, {179.4471f, 259},
     {182.6459f, 271}, {186.0534f, 285}, {187.8539f, 293}, {189.5579f, 301}, {192.3357f, 315},
     {193.8145f, 323}, {195.5592f, 333}, {198.1418f, 349}, {199.6334f, 359}, {200.7631f, 367},
     {202.1125f, 377}, {203.3815f, 387}, {204.3509f, 395}, {205.7256f, 407}, {206.5921f, 415},
     {207.6274f, 425}}};
struct Beam
{
    Vec2 lamp, forward;
    float scale, focus;
    Pitch axis;
};
struct WallHit
{
    float enter, leave;
    Vec2 normal;
};
std::optional<WallHit> intersect(Vec2 origin, Vec2 direction, const Rect &box)
{
    WallHit hit{-std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(), {}};
    const auto slab = [&](float p, float d, float lo, float length, Vec2 inward) {
        if (std::abs(d) < 1e-6f)
            return p >= lo && p <= lo + length;
        float a = (lo - p) / d, b = (lo + length - p) / d;
        if (a > b)
        {
            std::swap(a, b);
            inward = {-inward.x, -inward.y};
        }
        if (a > hit.enter)
        {
            hit.enter = a;
            hit.normal = inward;
        }
        hit.leave = std::min(hit.leave, b);
        return hit.leave >= hit.enter;
    };
    if (!slab(origin.x, direction.x, box.position.x, box.size.x, {1, 0}) ||
        !slab(origin.y, direction.y, box.position.y, box.size.y, {0, 1}) || hit.leave <= 0 ||
        hit.enter > hit.leave)
        return std::nullopt;
    hit.enter = std::max(0.f, hit.enter);
    return hit;
}

Beam makeBeam(Vec2 center, Vec2 aim, Vec2 facing, float reach, std::span<const Rect> walls)
{
    const auto emitter = uiFlashlightAim(center, aim, facing, reach, walls);
    const float scale = reach / range;
    const float target = emitter.groundDistance / scale;
    const auto &table = calibratedPeaks;
    const auto upper = std::lower_bound(table.begin(), table.end(), target,
                                        [](const Peak &p, float x) { return p.position < x; });
    float axis = 0;
    if (upper == table.end())
        axis = table.back().axis + target - table.back().position;
    else if (upper != table.begin())
    {
        const auto &lower = *(upper - 1);
        axis = std::lerp(lower.axis, upper->axis,
                         (target - lower.position) / (upper->position - lower.position));
    }
    const float end = std::min(.87f * range, table.back().position - 4.f);
    const float start = std::max(1.f, std::min(.60f * range, end - 32.f));
    return {emitter.origin, emitter.direction, scale, 1.f - smooth(start, end, target), pitch(axis)};
}
SDL_FColor irradiance(const Beam &beam, Vec2 alongRay, float d, float z, Vec2 inward, bool wall)
{
    constexpr SDL_FColor unlit{1.f, .99f, 1.f, 0.f};
    const float dz = z - height;
    const float d2 = d * d + dz * dz;
    if (d2 >= square(range) || d2 < .01f)
        return unlit;
    const float along = d * dot(alongRay, beam.forward);
    const float depth = along * beam.axis.horizontal - dz * beam.axis.down;
    if (depth <= .01f)
        return unlit;
    const float u = d * (-alongRay.x * beam.forward.y + alongRay.y * beam.forward.x) / depth;
    const float v = (along * beam.axis.down + dz * beam.axis.horizontal) / depth;
    const float spillRadius = square(u / spillX) + square(v / (v < 0 ? .69f : .56f));
    if (spillRadius >= 1)
        return unlit;
    const float incidence = (wall ? d * dot(alongRay, inward) : -dz) / std::sqrt(d2);
    const float falloff = attenuation(d2, incidence);
    const float core = coreLobe(u, v);
    const float direct = (core * beam.focus + .1f * square(1.f - spillRadius)) * falloff;
    const float warmth = core * (1.f - core) * 4 * .035f * falloff * beam.focus;
    // SDL's fixed-function mixer retains the terrain below. Bound the response
    // to preserve detail on a directly illuminated wall or pale paving.
    const float gain = 1.f - std::exp(-3.45f * direct);
    const float warm = std::clamp(warmth * 4.f, 0.f, .15f);
    // A bounded highlight keeps at least 26% of the actual material even
    // at peak output. White paint and grey concrete cannot clip together.
    return {1.f, .99f - warm * .55f, 1.f - warm, .74f * gain};
}

// Clip a ground ray against the outer angular box before sampling the radial
// grid. The ellipse lies inside this box. Behind the lamp most rays are empty.
struct DistanceInterval
{
    float begin = 0, end = range;
};
DistanceInterval groundWindow(const Beam &b, Vec2 ray)
{
    DistanceInterval w;
    const float along = dot(ray, b.forward), across = std::abs(ray.x * b.forward.y - ray.y * b.forward.x);
    const float axial = along * b.axis.horizontal, base = height * b.axis.down;
    const float vertical = along * b.axis.down, offset = -height * b.axis.horizontal;
    // Keep coefficient*d + intercept >= 0.
    const auto clip = [&](float coefficient, float intercept) {
        if (coefficient > 0)
            w.begin = std::max(w.begin, -intercept / coefficient);
        else if (coefficient < 0)
            w.end = std::min(w.end, -intercept / coefficient);
        else if (intercept < 0)
            w.end = -1;
    };
    clip(axial, base);
    clip(spillX * axial - across, spillX * base);
    clip(.56f * axial - vertical, .56f * base - offset);
    clip(.69f * axial + vertical, .69f * base + offset);
    return w;
}

struct MuzzleLight {
    float intensity;
    const UiRaidVisibilityV6 *visibility;

    SDL_FColor sample(const Beam &beam, Vec2 ray, float d, Vec2 normal, bool wall) const {
        // Test the free-space side of a receiver, including the final ground vertex.
        const Vec2 probe = at(beam.lamp, ray, std::max(0.F, d * beam.scale - 1.F));
        const float coverage = visibility ? visibility->exposure(probe).coverage : 1.F;
        const float falloff = square(std::max(0.F, 1.F - d / range));
        const float incidence = wall ? std::max(0.F, dot(ray, normal)) : 1.F;
        const float lobe = .65F + .35F * std::max(0.F, dot(ray, beam.forward));
        return {1.F, .79F, .44F, intensity * falloff * incidence * lobe * coverage};
    }
};

void buildMesh(const Beam &beam, std::span<const Rect> walls, std::vector<SDL_Vertex> &vertices,
               std::vector<int> &indices, const MuzzleLight *pulse = nullptr)
{
    vertices.clear();
    indices.clear();
    // Each obstacle corner separates angular intervals. The midpoint selects
    // one continuous receiver face for both ends of that interval. Thus a
    // triangle can never bridge the discontinuity between a door and its gap.
    const float heading = std::atan2(beam.forward.y, beam.forward.x);
    std::vector<float> angles;
    for (int degree = -180; degree <= 180; degree += pulse ? 9 : 4)
        angles.push_back(degree * rad);
    for (int degree = -20; !pulse && degree <= 20; ++degree)
        angles.push_back(degree * rad);
    for (const auto &wall : walls)
        for (float x : {wall.position.x, wall.position.x + wall.size.x})
            for (float y : {wall.position.y, wall.position.y + wall.size.y})
                angles.push_back(std::remainder(std::atan2(y - beam.lamp.y, x - beam.lamp.x) - heading,
                                                2 * std::numbers::pi_v<float>));
    std::sort(angles.begin(), angles.end());
    const auto direction = [&](float a) { return Vec2{std::cos(heading + a), std::sin(heading + a)}; };
    // Finer spacing near the emitter resolves a short, narrow core.
    const auto &beamRadii = []() -> const std::vector<float> & {
        static const std::vector<float> values = [] {
            std::vector<float> v{0};
            while (v.back() < range)
                v.push_back(std::min(range, v.back() + std::clamp(v.back() * .047f, .7f, 5.f)));
            return v;
        }();
        return values;
    }();
    constexpr std::array<float, 9> flashRadii{0, 12, 32, 56, 90, 134, 188, 240, range};
    const std::span<const float> radii = pulse ? std::span<const float>{flashRadii}
                                               : std::span<const float>{beamRadii};
    for (std::size_t i = 1; i < angles.size(); ++i)
    {
        if (angles[i] - angles[i - 1] < 1e-6f)
            continue;
        const Vec2 mid = direction((angles[i] + angles[i - 1]) * .5f);
        const Rect *surface = nullptr;
        WallHit first{range * beam.scale, range * beam.scale, {}};
        for (const auto &wall : walls)
        {
            const auto hit = intersect(beam.lamp, mid, wall);
            if (hit && hit->enter < first.enter)
            {
                first = *hit;
                surface = &wall;
            }
        }
        if (first.enter < .001f)
            continue;
        const std::array<Vec2, 2> rays{direction(angles[i - 1]), direction(angles[i])};
        std::array<float, 2> ends{range, range}, faceThickness{};
        if (surface)
        {
            for (int j = 0; j < 2; ++j)
            {
                // Intersect the plane of the chosen face. Slab rounding on an
                // exact corner could otherwise jump to a farther rectangle.
                const float incidence = dot(rays[j], first.normal);
                ends[j] =
                    incidence > .00001f
                        ? std::min(range, first.enter * dot(mid, first.normal) / (incidence * beam.scale))
                        : range;
                if (auto h = intersect(beam.lamp, rays[j], *surface); h && incidence > .00001f)
                    faceThickness[j] = std::min(
                        {std::max(0.f, (h->leave / beam.scale) - ends[j]), (pulse ? 26.F/beam.scale : 6.F) / incidence, range - ends[j]});
            }
        }
        std::array<SDL_Vertex, 2> previous{};
        bool hasPrevious = false;
        const auto strip = [&](const std::array<SDL_Vertex, 2> &next) {
            if (hasPrevious &&
                (previous[0].color.a + previous[1].color.a + next[0].color.a + next[1].color.a) > .0005f)
            {
                const int s = static_cast<int>(vertices.size());
                vertices.insert(vertices.end(), {previous[0], previous[1], next[0], next[1]});
                indices.insert(indices.end(), {s, s + 1, s + 2, s + 1, s + 3, s + 2});
            }
            previous = next;
            hasPrevious = true;
        };
        const auto left = pulse ? DistanceInterval{} : groundWindow(beam, rays[0]);
        const auto right = pulse ? DistanceInterval{} : groundWindow(beam, rays[1]);
        const float lo = std::min(left.begin, right.begin), hi = std::max(left.end, right.end);
        const auto start = std::lower_bound(radii.begin() + 1, radii.end(), lo) - 1;
        const auto last = std::min(radii.end() - 1, std::lower_bound(radii.begin(), radii.end(), hi));
        for (auto it = start; it <= last && lo <= hi; ++it)
        {
            const float radius = *it;
            std::array<SDL_Vertex, 2> row;
            for (int j = 0; j < 2; ++j)
            {
                const float d = std::min(ends[j], radius);
                const auto p = at(beam.lamp, rays[j], d * beam.scale);
                row[j] = {{p.x, p.y}, pulse ? pulse->sample(beam, rays[j], d, {}, false)
                    : irradiance(beam, rays[j], d, 0, {}, false), {}};
            }
            strip(row);
            if (radius >= std::max(ends[0], ends[1]))
                break;
        }
        if (!surface)
            continue;
        // Project a short vertical receiver strip into the actual top-down wall
        // footprint. The front-face light and ground light share the emitter.
        hasPrevious = false;
        // The first opaque receiver absorbs the pulse inside its actual thickness.
        const int faceSlices = pulse ? 4 : 8;
        for (int slice = 0; slice <= faceSlices; ++slice)
        {
            const float h = static_cast<float>(slice) / faceSlices;
            std::array<SDL_Vertex, 2> row;
            for (int j = 0; j < 2; ++j)
            {
                const auto p = at(beam.lamp, rays[j], (ends[j] + h * faceThickness[j]) * beam.scale);
                row[j] = {{p.x, p.y},
                          pulse ? pulse->sample(beam, rays[j], ends[j], first.normal, true)
                                : irradiance(beam, rays[j], ends[j], h * height * 1.65f, first.normal, true),
                          {}};
                if(pulse)row[j].color.a*=1.25F-.95F*h;
            }
            strip(row);
        }
    }
}
void collectNearby(Vec2 center, float radius, std::span<const Rect> blockers, std::vector<Rect> &nearby)
{
    nearby.clear();
    for (const Rect &r : blockers)
    {
        const float x = std::clamp(center.x, r.position.x, r.position.x + r.size.x) - center.x;
        const float y = std::clamp(center.y, r.position.y, r.position.y + r.size.y) - center.y;
        if (x * x + y * y <= square(radius))
            nearby.push_back(r);
    }
}
void drawLightMesh(SDL_Renderer *renderer, const std::vector<SDL_Vertex> &vertices, const std::vector<int> &indices)
{
    if (indices.empty())
        return;
    SDL_BlendMode original{};
    SDL_GetRenderDrawBlendMode(renderer, &original);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                       indices.data(), static_cast<int>(indices.size()));
    SDL_SetRenderDrawBlendMode(renderer, original);
}
} // namespace

UiFlashlightAim uiFlashlightAim(Vec2 center, Vec2 aim, Vec2 facing, float reach,
    std::span<const Rect> walls) noexcept
{
    const Vec2 delta{aim.x - center.x, aim.y - center.y};
    const float distance = std::hypot(delta.x, delta.y);
    const Vec2 forward = distance > .001f ? Vec2{delta.x / distance, delta.y / distance} : facing;
    float offset = std::min(8.f * reach / range, distance * .4f);
    // Keep the lamp on the player's side when the barrel touches cover.
    for (const auto &wall : walls) {
        if (offset <= 0.0F) break;
        if (const auto hit = intersect(center, forward, wall))
            offset = std::min(offset, std::max(0.f, hit->enter - .01f));
    }
    return {at(center, forward, offset), forward, distance - offset};
}

void UiWeaponFlashlight::draw(SDL_Renderer *renderer, Vec2 center, Vec2 aim, Vec2 facing, float reach,
                              std::span<const Rect> blockers)
{
    if (!renderer || !(reach > 0.f))
        return;
    collectNearby(center, reach * 1.03f, blockers, nearby_);
    const bool unchanged =
        reach_ == reach && same(center, center_) && same(aim, aim_) && same(facing, facing_) &&
        std::equal(nearby_.begin(), nearby_.end(), walls_.begin(), walls_.end(),
                   [](Rect a, Rect b) { return same(a.position, b.position) && same(a.size, b.size); });
    if (!unchanged)
    {
        center_ = center;
        aim_ = aim;
        facing_ = facing;
        reach_ = reach;
        walls_.swap(nearby_);
        buildMesh(makeBeam(center, aim, facing, reach, walls_), walls_, vertices_, indices_);
    }
    drawLightMesh(renderer, vertices_, indices_);
}

void drawUiMuzzleLight(SDL_Renderer *renderer, Vec2 source, Vec2 direction, float radius, float intensity,
                       std::span<const Rect> walls, const UiRaidVisibilityV6 *visibility)
{
    if (!renderer || intensity <= 0.F || radius <= 0.F) return;
    const Beam beam{source, direction, radius / range, 0.F, {}};
    const MuzzleLight light{intensity, visibility};
    std::vector<Rect> nearby;
    collectNearby(source, radius, walls, nearby);
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    buildMesh(beam, nearby, vertices, indices, &light);
    drawLightMesh(renderer, vertices, indices);
}
