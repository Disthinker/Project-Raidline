#include "vfx_fire_light.h"

#include "raid_space_spatial_index.h"
#include "ui_raid_visibility_v6.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace
{
constexpr float pi = std::numbers::pi_v<float>;
constexpr std::array<Vec2, 3> lobes{{{-34, 0}, {0, -8}, {35, 1}}};
float square(float x)
{
    return x * x;
}
float fade(float x)
{
    x = std::clamp(x, 0.F, 1.F);
    return x * x * (3.F - 2.F * x);
}
Vec2 at(Vec2 p, Vec2 d, float t)
{
    return {p.x + d.x * t, p.y + d.y * t};
}
float distance2(Vec2 a, Vec2 b)
{
    return square(a.x - b.x) + square(a.y - b.y);
}
bool inMap(Vec2 p, const RaidSpaceBlockerIndex &geometry)
{
    const Vec2 size = geometry.worldSize();
    return p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y;
}
Vec2 direction(float a)
{
    if (std::abs(a) >= pi - 1.e-6F) return {-1, 0};
    return {std::cos(a), std::sin(a)};
}

// Alpha-weighted emissive energy, sampled every 6 loop / 5 transition
// frames of hybrid_fire_v1. Each row is a tile, values in 1/1000 lamps.
// Filtering the small curves avoids GPU readback (including in the scope).
constexpr int energy[6][22] = {
    {0, 17, 29, 52, 49, 71, 103, 114, 118, 72, 52, 50, 58, 67, 103, 111, 56, 16, 0, 0, 0, 0},
    {0, 51, 115, 145, 128, 97, 87, 89, 94, 95, 129, 154, 151, 98, 87, 78, 27, 1, 0, 0, 0, 0},
    {0, 19, 73, 114, 166, 166, 130, 91, 93, 92, 92, 86, 147, 174, 130, 88, 37, 4, 0, 0, 0, 0},
    {0, 3, 5, 6, 7, 8, 12, 11, 9, 11, 10, 7, 7, 8, 12, 9, 3, 0, 0, 0, 0, 0},
    {0, 0, 3, 3, 3, 3, 2, 2, 3, 2, 4, 5, 3, 2, 2, 3, 1, 0, 0, 0, 0, 0},
    {0, 1, 3, 3, 4, 6, 7, 6, 6, 7, 8, 4, 4, 6, 7, 4, 1, 0, 0, 0, 0, 0}};

struct Face
{
    // Relative to the source. Only the source-facing edges participate.
    bool vertical;
    float plane, low, high, depth;
    float component(Vec2 ray) const { return vertical ? ray.x : ray.y; }
    float hit(Vec2 ray, float pad = 0) const
    {
        const float c = component(ray);
        if (plane * c <= 0.F) return 1.e9F;
        const float t = plane / c, y = t * (vertical ? ray.y : ray.x);
        return y >= low - pad && y <= high + pad ? t : 1.e9F;
    }
};

struct Mesh
{
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    std::vector<float> angles;
    std::vector<Face> faces;
    std::vector<std::size_t> nearby;

    void receivers(const RaidSpaceBlockerIndex &geometry, Vec2 p, float radius)
    {
        faces.clear();
        angles.clear();
        for (int i = -20; i <= 20; ++i)
            angles.push_back(pi * i / 20.F);
        geometry.queryCandidateIndices({{p.x - radius, p.y - radius}, {radius * 2, radius * 2}}, nearby);
        for (auto i : nearby)
        {
            const Rect w = geometry.blockerBounds(i);
            float x = w.position.x - p.x, y = w.position.y - p.y, r = x + w.size.x, b = y + w.size.y;
            // A committed endpoint can lie exactly on a closed face. Keep
            // a subpixel positive near plane for rays heading into it.
            constexpr float eps = .001F;
            if (std::abs(x) < eps) x = eps;
            if (std::abs(y) < eps) y = eps;
            if (std::abs(r) < eps) r = -eps;
            if (std::abs(b) < eps) b = -eps;
            if (x >= radius || y >= radius || r <= -radius || b <= -radius) continue;
            if (x > 0 || r < 0) faces.push_back({true, x > 0 ? x : r, y, b, std::min(3.F, w.size.x)});
            if (y > 0 || b < 0) faces.push_back({false, y > 0 ? y : b, x, r, std::min(3.F, w.size.y)});
            for (float u : {x, r})
                for (float v : {y, b})
                {
                    const bool xFace = u == x ? u > 0 : u < 0;
                    const bool yFace = v == y ? v > 0 : v < 0;
                    if (!xFace && !yFace) continue;
                    const float a = std::atan2(v, u);
                    angles.push_back(a);
                    if (xFace != yFace)
                    {
                        // Only the two exterior tangents cast a penumbra.
                        const float cross = u * (y + b) - v * (x + r);
                        angles.push_back(std::clamp(a + (cross > 0 ? -.049F : .049F), -pi, pi));
                    }
                }
        }
        std::sort(angles.begin(), angles.end());
    }

    // Split at every corner. A single interval uses one receiver plane for
    // both ends, so a door jamb cannot pull a floor triangle through a wall.
    void cast(Vec2 origin, float radius, SDL_FColor tone, float strength, const UiRaidVisibilityV6 *view)
    {
        const float atSource = view ? view->exposure(origin).coverage : 1.F;
        for (std::size_t i = 1; i < angles.size(); ++i)
        {
            const float a = angles[i - 1], b = angles[i];
            if (b - a < 1.e-6F) continue;
            const Vec2 mid = direction((a + b) * .5F);
            const Face *face = nullptr;
            float first = 1.e9F;
            for (const auto &f : faces)
            {
                const float d = f.hit(mid);
                if (d < first)
                {
                    first = d;
                    face = &f;
                }
            }
            const Vec2 rays[]{direction(a), direction(b)};
            float end[]{radius, radius}, depth[2]{}, incidence[2]{};
            if (face)
                for (int j = 0; j < 2; ++j)
                {
                    const Vec2 ray = rays[j];
                    const float c = face->component(ray), tangent = face->vertical ? ray.y : ray.x;
                    if (c * face->plane <= 0) continue;
                    end[j] = std::min(radius, face->plane / c);
                    incidence[j] = std::abs(c);
                    const float side =
                        std::abs(tangent) < 1.e-6F ? radius : (tangent > 0 ? face->high : face->low) / tangent;
                    depth[j] =
                        std::max(0.F, std::min({radius - end[j], side - end[j], face->depth / incidence[j]}));
                }

            // A corner ray belongs to two intervals. Both must include the
            // identical near vertex before the open side continues past it.
            float corner[]{end[0], end[1]};
            for (const auto &f : faces)
                for (int j = 0; j < 2; ++j)
                    corner[j] = std::min(corner[j], f.hit(rays[j], .0005F));
            float hitCoverage[]{-1, -1};
            const int base = static_cast<int>(vertices.size());
            auto band = [&](float d0, float d1, bool wall = false, bool inside = false) {
                const int start = static_cast<int>(vertices.size());
                for (int j = 0; j < 2; ++j)
                {
                    const float t = std::min(j ? d1 : d0, end[j]);
                    const auto ray = rays[j];
                    const auto p = at(origin, ray, t + (inside ? depth[j] : 0.F));
                    const float edge = 1.F - fade((t - corner[j]) / 9.F);
                    float coverage = 1.F;
                    if (view && edge > 0 && t < radius)
                    {
                        const float probe = std::min(t, std::max(0.F, end[j] - .8F));
                        if (probe == 0)
                            coverage = atSource;
                        else if (t == end[j] && hitCoverage[j] >= 0)
                            coverage = hitCoverage[j];
                        else
                        {
                            coverage = view->exposure(at(origin, ray, probe)).coverage;
                            if (t == end[j]) hitCoverage[j] = coverage;
                        }
                    }
                    if (!(edge * coverage > 0) || t >= radius)
                    {
                        vertices.push_back({{p.x, p.y}, {}, {}});
                        continue;
                    }
                    const float dist = t * std::sqrt(1.F + .0816F * square(ray.y));
                    const float falloff =
                        std::pow(fade(1.F - dist / radius), 1.1F) / (1.F + square(dist / 103.F));
                    const float nearGain =
                        .88F + .19F * std::exp(-square(t * ray.x / 53.F) - square(t * ray.y / 32.F));
                    const float surface = wall ? (inside ? .48F : 1.60F) * incidence[j] : 1.F;
                    const float exposure = strength * nearGain * falloff * surface * coverage * edge;
                    auto shoulder = [&](float channel) {
                        return -.86F * std::expm1(-channel * exposure / .86F);
                    };
                    vertices.push_back(
                        {{p.x, p.y}, {shoulder(tone.r), shoulder(tone.g), shoulder(tone.b), 1.F}, {}});
                }
                if (start != base && !(wall && !inside))
                {
                    const auto *quad = vertices.data() + start - 2;
                    if (quad[0].color.r + quad[1].color.r + quad[2].color.r + quad[3].color.r < .004F) return;
                    indices.push_back(start - 2);
                    indices.push_back(start - 1);
                    indices.push_back(start);
                    indices.push_back(start - 1);
                    indices.push_back(start + 1);
                    indices.push_back(start);
                }
            };
            float prev = 0;
            for (float d : {0.F, 18.F, 39.F, 66.F, 103.F, 152.F, 213.F, 272.F, radius})
            {
                const auto split = [&](int j) {
                    return corner[j] < end[j] - .01F && corner[j] > prev && corner[j] < d;
                };
                if (split(0) || split(1)) band(split(0) ? corner[0] : d, split(1) ? corner[1] : d);
                band(d, d);
                if (d >= std::max(end[0], end[1])) break;
                prev = d;
            }
            if (depth[0] + depth[1] > .01F)
            {
                band(radius, radius, true, false);
                band(radius, radius, true, true);
            }
        }
    }
};
} // namespace

VfxFireLight::VfxFireLight(Rect visible, float ambient, const RaidSpaceBlockerIndex &geometry,
                           const UiRaidVisibilityV6 *view)
    : visible_(visible), gain_(std::lerp(1.02F, .22F, fade(ambient))), geometry_(geometry), view_(view)
{
}

bool VfxFireLight::nearby(Vec2 p, float age) const
{
    constexpr float margin = 365.F;
    return age >= 0 && std::isfinite(age) && inMap(p, geometry_) && p.x >= visible_.position.x - margin &&
           p.y >= visible_.position.y - margin && p.x <= visible_.position.x + visible_.size.x + margin &&
           p.y <= visible_.position.y + visible_.size.y + margin;
}

void VfxFireLight::add(Light l)
{
    if (!(l.power > .001F)) return;
    for (std::size_t i = 0; i < count_; ++i)
    {
        auto &s = lights_[i];
        if (l.tint == s.tint && distance2(l.point, s.point) < square(18.F) &&
            geometry_.hasLineOfSight(l.point, s.point))
        {
            if (l.power > s.power) s = l;
            return;
        }
    }
    if (count_ < kLimit)
        lights_[count_++] = l;
    else
    {
        auto it = std::min_element(lights_.begin(), lights_.end(),
                                   [](Light a, Light b) { return a.power < b.power; });
        if (l.power > it->power) *it = l;
    }
}

void VfxFireLight::flash(Vec2 p, float age, bool barrel)
{
    constexpr float white[]{1, .96F, .81F, .60F, .39F, .24F, .15F, .084F, .045F, .016F};
    if (age >= .85F) return;
    const int frame = static_cast<int>(age * 60.F + .00001F);
    const float power =
        barrel ? (.79F * std::exp(-age * 6.8F) + .41F * std::exp(-age * 1.85F)) * fade((.85F - age) / .40F)
               : (frame < 10 ? white[frame] : 0.F);
    const Vec2 raised{p.x, p.y - 6};
    add({inMap(raised, geometry_) && geometry_.hasLineOfSight(p, raised) ? raised : p, 355.F, power,
         barrel ? Light::Gold : Light::White});
}

void VfxFireLight::grenade(Vec2 p, float age)
{
    if (nearby(p, age)) flash(p, age, false);
}

void VfxFireLight::emitPatch(std::array<float, 3> &levels, Vec2 p, Vec2 offset, float t, float left,
                             float ignition, float release, int cycles, float bias, int tile) const
{
    if (tile < 0 || tile >= 6 || !geometry_.hasLineOfSight(p, at(p, offset, 1))) return;
    float frame;
    if (t < ignition)
        frame = 6.F * t / ignition;
    else if (left < release)
        frame = 14.F + 6.F * (1.F - left / release);
    else
    {
        const float u = (t - ignition) / std::max(.001F, t + left - ignition - release);
        const float phase = std::clamp(u + bias * std::sin(2 * pi * u), 0.F, 1.F);
        frame = 6.F + 8.F * std::fmod(phase * cycles, 1.F);
    }
    if (!(frame >= 0.F && frame <= 20.F)) return;
    const auto &row = energy[tile];
    const int j = static_cast<int>(frame);
    levels[offset.x < -19.F  ? 0
           : offset.x > 19.F ? 2
                             : 1] += .001F * std::lerp(float(row[j]), float(row[j + 1]), frame - j);
}

void VfxFireLight::spread(Vec2 origin, const std::array<float, 3> &levels, float scale)
{
    // Three moving energy weights, one soft emitter. One shadow boundary
    // keeps door edges continuous and bounds fill cost when fires overlap.
    float total = 0;
    Vec2 weighted{};
    for (int i = 0; i < 3; ++i)
    {
        const auto point = at(origin, lobes[i], scale);
        if (levels[i] <= .001F) continue;
        if (!inMap(point, geometry_) || !geometry_.hasLineOfSight(origin, point))
        {
            if (i == 1) total += levels[i]; // A close jamb cannot extinguish the root.
            continue;
        }
        weighted = at(weighted, lobes[i], levels[i] * scale);
        total += levels[i];
    }
    if (total <= .001F) return;
    const Vec2 center = at(origin, weighted, 1 / total);
    add({geometry_.hasLineOfSight(origin, center) ? center : origin, 305.F, total, Light::Amber});
}

void VfxFireLight::bottle(Vec2 origin, float age, float remaining, float radius)
{
    if (!nearby(origin, age) || !(remaining > 0) || !(radius > 0)) return;
    // Three regions of the accepted spill. Sample the centre first, then
    // the two sides. Use the live fuel clock even after re-entering a room.
    constexpr float mean[]{.313F, .294F, .254F};
    std::array<float, 3> levels{};
    const float scale = std::min(1.F, radius / 36.F);
    for (int i = 0; i < 3; ++i)
    {
        const float u = age * (5.3F + i * .46F) + i * 2.2F;
        const float grow = i == 1 ? fade((age - .09F) / .49F) : fade((age - .23F) / .47F);
        const float wave = 1.F + .067F * std::sin(u) + .056F * std::sin(2.07F * u + .64F);
        levels[i] = mean[i] * wave * grow * fade((remaining - .055F) / .89F);
    }
    spread(origin, levels, scale);
}

void VfxFireLight::draw(SDL_Renderer *renderer) const
{
    if (!renderer || !count_) return;
    Mesh mesh;
    mesh.vertices.reserve(count_ * 900);
    mesh.indices.reserve(count_ * 2400);
    constexpr SDL_FColor tones[]{{466 / 255.F, 393 / 255.F, 267 / 255.F, 1},
                                 {480 / 255.F, 247 / 255.F, 79 / 255.F, 1},
                                 {202 / 255.F, 90 / 255.F, 25 / 255.F, 1}};
    for (std::size_t i = 0; i < count_; ++i)
    {
        const auto &s = lights_[i];
        if (!geometry_.hasLineOfSight(s.point, s.point)) continue;
        float sum = 0.F;
        for (std::size_t j = 0; j < count_; ++j)
        {
            const float w = 1.F - distance2(s.point, lights_[j].point) / square(148.F);
            if (w > 0 && (i == j || geometry_.hasLineOfSight(s.point, lights_[j].point)))
                sum += lights_[j].power * w;
        }
        const float limit = s.tint == Light::Amber ? .94F : 1.34F;
        mesh.receivers(geometry_, s.point, s.radius);
        mesh.cast(s.point, s.radius, tones[s.tint], gain_ * s.power * std::min(1.F, limit / sum), view_);
    }
    if (mesh.indices.empty()) return;
    SDL_BlendMode old{};
    SDL_GetRenderDrawBlendMode(renderer, &old);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(renderer, nullptr, mesh.vertices.data(), static_cast<int>(mesh.vertices.size()),
                       mesh.indices.data(), static_cast<int>(mesh.indices.size()));
    SDL_SetRenderDrawBlendMode(renderer, old);
}
