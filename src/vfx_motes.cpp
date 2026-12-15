#include "vfx_motes.h"

#include "raid_space_spatial_index.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace
{
float square(float x)
{
    return x * x;
}
float smooth(float x)
{
    x = std::clamp(x, 0.F, 1.F);
    return x * x * (3.F - 2.F * x);
}
Vec2 offset(Vec2 p, Vec2 d, float t)
{
    return {p.x + t * d.x, p.y + t * d.y};
}
Vec2 minus(Vec2 a, Vec2 b)
{
    return {a.x - b.x, a.y - b.y};
}
float cross(Vec2 a, Vec2 b)
{
    return a.x * b.y - a.y * b.x;
}
bool finite(Vec2 p)
{
    return std::isfinite(p.x) && std::isfinite(p.y);
}

struct Bounds
{
    float left, top, right, bottom;
    bool contains(Vec2 p) const { return p.x >= left && p.y >= top && p.x < right && p.y < bottom; }
    bool overlaps(const Bounds &b) const
    {
        return right > b.left && bottom > b.top && left < b.right && top < b.bottom;
    }
};

// Independent triangles preserve individual pixel highlights in scaled software views.
struct Paint
{
    SDL_Renderer *renderer;
    std::array<SDL_Vertex, 768> vertices;
    int count{};

    void flush()
    {
        if (!count) return;
        static constexpr auto sequence = [] {
            std::array<int, 768> indices{};
            for (int i = 0; i < static_cast<int>(indices.size()); ++i)
                indices[i] = i;
            return indices;
        }();
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), count, sequence.data(), count);
        count = 0;
    }

    void quad(SDL_Vertex a, SDL_Vertex b, SDL_Vertex c, SDL_Vertex d)
    {
        if (count == static_cast<int>(vertices.size())) flush();
        vertices[count++] = a;
        vertices[count++] = b;
        vertices[count++] = c;
        vertices[count++] = a;
        vertices[count++] = c;
        vertices[count++] = d;
    }
};

SDL_Vertex vertex(Vec2 p, bool lamp, float alpha)
{
    const SDL_FColor color = lamp ? SDL_FColor{.87F, .94F, 1.F, alpha} : SDL_FColor{1.F, .86F, .6F, alpha};
    return {{p.x, p.y}, color, {}};
}

struct Shaft
{
    Vec2 origin, axis, halfSpan;
    float power;
    bool lamp;
    Bounds bounds{};
    bool nearBlocker{};

    Vec2 point(float u, float t) const { return offset(offset(origin, axis, t), halfSpan, lamp ? u * t : u); }

    // u follows the opening, t follows its projected rays. No camera-dependent
    // particle seeding and no coupling between pointing the lamp and the clock.
    float exposure(Vec2 p, const RaidSpaceBlockerIndex &walls) const
    {
        if (!bounds.contains(p)) return 0;
        const Vec2 d = minus(p, origin);
        const float det = cross(halfSpan, axis);
        const float t = cross(halfSpan, d) / det;
        if (t <= 0 || t >= 1) return 0;
        const float u = cross(d, axis) / (det * (lamp ? t : 1.F));
        if (std::abs(u) >= 1.F) return 0;
        const float depth = smooth(t * 24) * smooth((1 - t) * 6);
        const float energy = lamp ? (1.F - std::exp(-4.4F * std::exp(-4.F * u * u) * square(1.F - t * t)))
                                  : smooth((1.F - std::abs(u)) * 7.F);
        const float result = depth * energy * power;
        if (result <= .02F || (nearBlocker && !walls.hasLineOfSight(point(u, 0), p))) return 0;
        return result;
    }
};

// Sweep a whole band, not just the centre ray. Expanding the blocker by the
// half-width of the band prevents even a narrow pillar from leaking light.
float stopBefore(Vec2 origin, Vec2 dir, Vec2 pad, Rect obstacle)
{
    float enter = 0, leave = 1;
    const auto slab = [&](float start, float delta, float lo, float hi) {
        if (std::abs(delta) < 1e-6F) return start >= lo && start <= hi;
        float a = (lo - start) / delta, b = (hi - start) / delta;
        if (a > b) std::swap(a, b);
        enter = std::max(enter, a);
        leave = std::min(leave, b);
        return enter <= leave;
    };
    if (!slab(origin.x, dir.x, obstacle.position.x - pad.x, obstacle.position.x + obstacle.size.x + pad.x) ||
        !slab(origin.y, dir.y, obstacle.position.y - pad.y, obstacle.position.y + obstacle.size.y + pad.y))
        return 1.F;
    return enter;
}

struct Scene
{
    Paint &paint;
    const RaidSpaceBlockerIndex &walls;
    const VfxMotes::Visible &visible;
    Bounds clip;
    float time;

    bool shown(Vec2 p) const { return clip.contains(p) && (!visible || visible(p)); }

    void scatter(Shaft &s, std::vector<std::size_t> &candidates) const
    {
        // Include the farthest centre in a 2x2 glint. If no silhouette
        // overlaps this entire box, both segments to every pixel are clear.
        const Bounds box{s.bounds.left - 2, s.bounds.top - 2, s.bounds.right + 2, s.bounds.bottom + 2};
        walls.queryCandidateIndices({{box.left, box.top}, {box.right - box.left, box.bottom - box.top}},
                                    candidates);
        std::erase_if(candidates, [&](std::size_t k) {
            const auto b = walls.blockerBounds(k);
            return !box.overlaps({b.position.x, b.position.y, b.position.x + b.size.x, b.position.y + b.size.y});
        });
        s.nearBlocker = !candidates.empty();
        const int columns =
            s.lamp ? 8 : std::clamp(static_cast<int>(std::hypot(s.halfSpan.x, s.halfSpan.y) * .23F), 4, 10);
        constexpr int rows = 9;
        // Share only exactly coincident grid vertices. A wall can truncate one
        // band earlier, so comparing row numbers alone would reuse a wrong ray.
        struct Edge
        {
            int column{-1};
            float depth{};
            bool lit{};
        };
        std::array<Edge, rows + 1> shared{};
        const Vec2 pad{std::abs(s.halfSpan.x) / columns, std::abs(s.halfSpan.y) / columns};
        for (int i = 0; i < columns; ++i)
        {
            const float a = i * 2.F / columns - 1, b = (i + 1) * 2.F / columns - 1;
            const float u = .5F * (a + b);
            const Vec2 start = s.point(u, 0), ray = minus(s.point(u, 1), start);
            float limit = 1.F;
            for (const auto k : candidates)
                limit = std::min(limit, stopBefore(start, ray, pad, walls.blockerBounds(k)));
            // Stay on the lit side of a solid face. Sampling exactly on that
            // face would discard the whole last strip at a closed obstacle.
            if (limit < 1.F) limit -= .55F / std::max(1.F, std::hypot(ray.x, ray.y));
            if (limit <= 0) continue;

            // Warm glass projects a broad softly fading pool. The cool beam is
            // only a faint airborne component; the existing lamp owns the floor.
            const auto edge = [&](float v) {
                return s.lamp ? square(1.F - v * v) * std::exp(-3.F * v * v) : smooth((1.F - std::abs(v)) * 10);
            };
            const float left = edge(a), right = edge(b);
            const float drift = .95F + .05F * std::sin(time * .64F + u * 11);
            const auto rowVisible = [&](int row, float depth, Vec2 l, Vec2 r) {
                auto &last = shared[row];
                const bool lit = last.column == i && last.depth == depth ? last.lit : shown(l);
                if (!lit) return false;
                last = {i + 1, depth, (s.lamp && !row) || shown(r)};
                return last.lit;
            };
            Vec2 p = s.point(a, 0), q = s.point(b, 0);
            bool previous = rowVisible(0, 0, p, q);
            float last = 0;
            for (int j = 1; j <= rows; ++j)
            {
                const float t = std::min(j / float(rows), limit);
                const Vec2 r = s.point(a, t), w = s.point(b, t);
                const bool current = rowVisible(j, t, r, w);
                const float density = s.lamp ? .083F * smooth(10 * t) * square(1 - t * t)
                                             : (.19F + .31F * smooth((t - .31F) * 5)) * smooth((1 - t) * 9);
                const float next = s.power * drift * density;
                if (previous && current && shown({(p.x + w.x) * .5F, (p.y + w.y) * .5F}))
                    paint.quad(vertex(p, s.lamp, left * last), vertex(q, s.lamp, right * last),
                               vertex(w, s.lamp, right * next), vertex(r, s.lamp, left * next));
                p = r;
                q = w;
                previous = current;
                last = next;
                if (t >= limit) break;
            }
        }
    }

    void fleck(Vec2 p, float sheen, std::span<const Shaft> shafts) const
    {
        float peak = 0;
        bool lamp = false;
        bool checkPixel = false;
        for (const auto &s : shafts)
        {
            const float energy = s.exposure(p, walls);
            if (energy > peak)
            {
                peak = energy;
                lamp = s.lamp;
                checkPixel = s.nearBlocker;
            }
        }
        const float gain = std::min(.98F, peak * sheen);
        if (gain < .065F || !clip.contains(p)) return;
        // A faint mote gets one native pixel. Only highlights share their
        // energy with neighbouring pixels. Test every final pixel at its
        // centre and reject even a subpixel step across a thin divider.
        const float x = std::floor(p.x), y = std::floor(p.y);
        const float split = smooth((gain - .38F) * 3.F);
        const int extent = split > 0 ? 2 : 1;
        for (int i = 0; i < extent; ++i)
            for (int j = 0; j < extent; ++j)
            {
                const Vec2 corner{x + i, y + j};
                const float weight =
                    std::lerp(i == 0 && j == 0 ? 1.F : 0.F,
                              (1 - std::abs(corner.x - p.x)) * (1 - std::abs(corner.y - p.y)), split);
                if (weight < .1F) continue;
                const Vec2 pixel{corner.x + .5F, corner.y + .5F};
                if (!shown(pixel) || (checkPixel && !walls.hasLineOfSight(p, pixel))) continue;
                const float alpha = std::min(1.F, gain * (1.F + .38F * split) * std::pow(weight, .79F));
                const auto c = lamp ? SDL_FColor{.96F, .975F, .99F, alpha} : SDL_FColor{1.F, .96F, .78F, alpha};
                const float l = corner.x, t = corner.y;
                paint.quad({{l, t}, c, {}}, {{l + 1, t}, c, {}}, {{l + 1, t + 1}, c, {}}, {{l, t + 1}, c, {}});
            }
    }
};

// A world-fixed lattice of jittered anchors supplies one persistent population
// to all light sources. Analytic drift avoids storing or simulating dark rooms.
std::uint32_t mix(std::uint32_t n)
{
    n ^= n >> 16;
    n *= 0x7feb352dU;
    n ^= n >> 15;
    n *= 0x846ca68bU;
    return n ^ (n >> 16);
}

void dust(const Scene &scene, std::span<const Shaft> shafts, std::uint32_t seed)
{
    constexpr float cell = 9.F, margin = 8.F;
    for (std::size_t i = 0; i < shafts.size(); ++i)
    {
        const auto b = shafts[i].bounds;
        const auto first = [](float v) { return static_cast<int>(std::floor((v - margin) / cell)); };
        const int x0 = first(std::max(b.left, scene.clip.left)), y0 = first(std::max(b.top, scene.clip.top));
        const int x1 = first(std::min(b.right, scene.clip.right) + 2 * margin);
        const int y1 = first(std::min(b.bottom, scene.clip.bottom) + 2 * margin);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const auto id = mix(seed ^ (std::uint32_t(x) * 0x9e3779b9U) ^ (std::uint32_t(y) * 0x85ebca6bU));
                const float phase = float(id & 65535U) * .00009587F;
                const float t = scene.time;
                const Vec2 p{(x + float(id >> 24) / 256) * cell + 5 * std::sin(phase + .63F * t) +
                                 1.8F * std::cos(.93F * t + 3 * phase),
                             (y + float((id >> 16) & 255U) / 256) * cell + 3.7F * std::cos(2 * phase + .57F * t) +
                                 2.1F * std::sin(phase - 1.2F * t)};
                if (!b.contains(p)) continue;
                // A fleck in overlapping beams is lit once, independent of order.
                bool previous = false;
                for (std::size_t k = 0; k < i; ++k)
                    if (shafts[k].bounds.contains(p))
                    {
                        previous = true;
                        break;
                    }
                if (previous) continue;
                const float sheen =
                    .52F + .29F * std::sin(phase * 5 + t * 1.95F) + .17F * std::cos(t * 3.16F + phase);
                const float reflectance = .39F + 1.1F * square(float(mix(id) >> 24) / 255.F);
                scene.fleck(p, reflectance * (.42F + .76F * sheen), shafts.subspan(i));
            }
    }
}
} // namespace

void VfxMotes::advance(std::string_view space, float dt)
{
    if (space.empty())
    {
        clear();
        return;
    }
    if (space_ != space)
    {
        space_ = space;
        seed_ = 60084;
        for (unsigned char c : space)
            seed_ = (seed_ ^ c) * 16777619U;
        elapsed_ = 0;
    }
    if (std::isfinite(dt) && dt > 0) elapsed_ = std::fmod(elapsed_ + dt, 628.31853071795865);
}

void VfxMotes::clear() noexcept
{
    space_.clear();
    elapsed_ = 0;
}

void VfxMotes::draw(SDL_Renderer *renderer, Rect view, const RaidSpaceBlockerIndex &walls, const Visible &visible,
                    std::span<const Aperture> openings, const Lamp &lamp) const
{
    if (!renderer || space_.empty() || !finite(view.position) || !finite(view.size)) return;
    const Vec2 size = walls.worldSize();
    const Bounds clip{std::max(0.F, view.position.x), std::max(0.F, view.position.y),
                      std::min(size.x, view.position.x + view.size.x),
                      std::min(size.y, view.position.y + view.size.y)};
    if (clip.right <= clip.left || clip.bottom <= clip.top) return;
    std::array<Shaft, kMaxOpenings + 1> sources;
    std::size_t count{};
    const auto add = [&](Vec2 origin, Vec2 direction, Vec2 halfSpan, float reach, float power, bool torch) {
        if (!finite(origin) || !finite(direction) || !finite(halfSpan) || !std::isfinite(reach) ||
            !std::isfinite(power) || power <= 0 || reach <= 0 || std::hypot(halfSpan.x, halfSpan.y) > 128.F)
            return;
        const float len = std::hypot(direction.x, direction.y);
        if (!(len > .001F) || !std::isfinite(len)) return;
        Shaft s{origin, offset({}, direction, std::min(reach, 480.F) / len), halfSpan, std::min(1.F, power), torch};
        if (std::abs(cross(s.halfSpan, s.axis)) < .01F) return;
        Bounds b{origin.x, origin.y, origin.x, origin.y};
        for (Vec2 p : {s.point(-1, 0), s.point(1, 0), s.point(-1, 1), s.point(1, 1)})
        {
            b.left = std::min(b.left, p.x);
            b.right = std::max(b.right, p.x);
            b.top = std::min(b.top, p.y);
            b.bottom = std::max(b.bottom, p.y);
        }
        if (!b.overlaps(clip)) return;
        s.bounds = b;
        sources[count++] = s;
    };
    for (const auto &opening : openings)
    {
        if (count >= kMaxOpenings) break;
        const auto half = offset({}, minus(opening.end, opening.start), .5F);
        add(offset(opening.start, half, 1), opening.direction, half, opening.reach, opening.power, false);
    }
    if (lamp.reach > 0 && std::isfinite(lamp.reach) && std::isfinite(lamp.groundDistance) &&
        lamp.groundDistance > 0)
    {
        const float len = std::hypot(lamp.direction.x, lamp.direction.y);
        if (len > .001F)
        {
            // Only the air near the raised axis glints. The far focus loses
            // contrast over the same 0.59..0.70 R interval as the ground light.
            const float target = lamp.groundDistance / lamp.reach;
            const float focus = 1.F - .80F * smooth((target - .59F) / .11F);
            const float reach = std::min({lamp.reach, 480.F, lamp.groundDistance + .42F * lamp.reach});
            const Vec2 side{-lamp.direction.y, lamp.direction.x};
            add(lamp.origin, lamp.direction, offset({}, side, .21F * reach / len), reach, focus, true);
        }
    }
    if (!count) return;

    SDL_BlendMode mode{};
    SDL_GetRenderDrawBlendMode(renderer, &mode);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    Paint paint;
    paint.renderer = renderer;
    const Scene scene{paint, walls, visible, clip, static_cast<float>(elapsed_)};
    const std::span<Shaft> beams{sources.data(), count};
    std::vector<std::size_t> candidates;
    for (auto &s : beams)
        scene.scatter(s, candidates);
    dust(scene, beams, seed_);
    paint.flush();
    SDL_SetRenderDrawBlendMode(renderer, mode);
}
