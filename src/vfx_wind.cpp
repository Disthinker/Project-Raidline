#include "vfx_wind.h"

#include "muzzle_smoke_motion.h"
#include "raid_space_spatial_index.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Kind = VfxWind::Kind;
constexpr float dt = 1.F / 120.F;
constexpr float pi = std::numbers::pi_v<float>;
constexpr float pad = .01F;

float unit(float x)
{
    return std::clamp(x, 0.F, 1.F);
}
float smooth(float x)
{
    x = unit(x);
    return x * x * (3.F - 2.F * x);
}
float approach(float rate)
{
    return -std::expm1(-dt * rate);
}
bool finitePoint(Vec2 p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::abs(p.x) < 1.e7F && std::abs(p.y) < 1.e7F;
}
bool valid(Rect r)
{
    return finitePoint(r.position) && finitePoint(r.size) && r.size.x > 0 && r.size.y > 0;
}
struct Noise
{
    std::uint32_t s;
    float pick(float a, float b)
    {
        s = s * 1664525U + 1013904223U;
        return std::lerp(a, b, static_cast<float>(s >> 8) * 0x1p-24F);
    }
};
std::uint32_t spaceSeed(std::string_view key)
{
    std::uint32_t hash = 2166136261U;
    for (unsigned char c : key)
        hash = (hash ^ c) * 16777619U;
    return hash;
}

struct Limits
{
    float left, top, right, bottom;

    bool accepts(Vec2 p) const { return p.x >= left && p.y >= top && p.x < right && p.y < bottom; }
    void intersect(Rect bounds)
    {
        left = std::max(left, bounds.position.x);
        top = std::max(top, bounds.position.y);
        right = std::min(right, bounds.position.x + bounds.size.x);
        bottom = std::min(bottom, bounds.position.y + bounds.size.y);
    }
};

// A closed door may now cover the original position. Retire that piece
// instead of jumping it across the door. Bound each short sweep on the
// approach side, including diagonal corners of very thin walls.
Limits room(Vec2 p, float r, float range, const RaidSpaceBlockerIndex &walls, std::vector<std::size_t> &nearby)
{
    Limits a{r, r, walls.worldSize().x - r, walls.worldSize().y - r};
    if (!walls.blockerCount()) return a;
    walls.queryCandidateIndices({{p.x - range, p.y - range}, {2 * range, 2 * range}}, nearby);
    for (auto id : nearby)
    {
        const auto &box = walls.blockerBounds(id);
        const float x = box.position.x - r, y = box.position.y - r;
        const float u = box.position.x + box.size.x + r, v = box.position.y + box.size.y + r;
        const float gapX = std::max(x - p.x, p.x - u), gapY = std::max(y - p.y, p.y - v);
        if (gapX > range || gapY > range) continue;
        if (gapX < 0 && gapY < 0) return {1, 1, 0, 0};
        if (gapX > gapY)
        {
            if (p.x <= x)
                a.right = std::min(a.right, x);
            else
                a.left = std::max(a.left, u);
        }
        else
        {
            if (p.y <= y)
                a.bottom = std::min(a.bottom, y);
            else
                a.top = std::max(a.top, v);
        }
    }
    return a;
}

struct Material
{
    float radius, stick, drag, slip, gravity, height;
};
constexpr Material material(Kind k)
{
    if (k == Kind::Bag) return {11.8F, 27, 2.65F, .51F, 123, 30};
    if (k == Kind::Leaf) return {4.7F, 21, 5.2F, .61F, 232, 8};
    return {8.6F, 33, 3.1F, .47F, 190, 13};
}

// Same signed wind and curl as existing smoke. A pressure front travels
// through the street. Wind is an input only; no new weather or RNG state.
Vec2 airflow(Vec2 p, float time, float wind)
{
    if (wind == 0.F) return {};
    const float phase = time - std::copysign(1.F, wind) * p.x / 420.F;
    const float gust = smooth((std::sin(phase * 1.82F) + .25F) * .9F);
    const float mean = wind * (1.25F + .96F * gust + .26F * smooth(std::abs(wind) / 48.F));
    const auto air = muzzle_smoke::air(p, time, mean);
    const float strength = smooth(std::abs(wind) / 28.F);
    return {std::lerp(mean, air.x, strength), air.y * strength - .16F * mean};
}

struct Piece
{
    Kind kind;
    unsigned motif;
    Vec2 p, velocity{}, trapped{};
    Material m;
    Noise noise;
    float height{}, rise{}, pitch{}, billow{}, flutter{}, pressure{}, cooldown{}, peel{};
    float phase, yaw, spin, mass, wait, snag, exposure;

    Piece(VfxWind::Seed seed, std::uint32_t id)
        : kind(seed.kind), motif(seed.motif % 4), p(seed.ground), m(material(kind)), noise{id},
          phase(noise.pick(0, 2 * pi)), yaw(noise.pick(-.88F, .88F)),
          spin(noise.pick(.78F, 1.17F) * (id & 1U ? -1.F : 1.F)), mass(noise.pick(.85F, 1.14F)),
          wait(noise.pick(0, .36F)), snag(noise.pick(.83F, 1.63F)), exposure(noise.pick(.79F, 1.13F))
    {
        m.stick *= mass;
        if (kind == Kind::Leaf)
        {
            m.stick *= std::array{.88F, 1.74F, 1.29F, 2.32F}[motif];
            peel = std::array{3.F, 10.F, 19.F, 31.F}[motif];
            m.height *= std::array{1.1F, .73F, .91F, .64F}[motif];
        }
        if (kind == Kind::Paper) peel = std::array{0.F, 12.F, 19.F, 8.F}[motif];
    }

    bool caught() const { return trapped.x != 0 || trapped.y != 0; }

    bool step(float t, float wind, const RaidSpaceBlockerIndex &walls, std::vector<std::size_t> &nearby)
    {
        const auto a = room(p, m.radius, 60.F, walls, nearby);
        if (!a.accepts(p) || a.right - a.left <= pad * 2 || a.bottom - a.top <= pad * 2) return false;
        const bool leaf = kind == Kind::Leaf, bag = kind == Kind::Bag;
        auto flow = airflow(p, t, wind);
        const float lx = p.x - a.left, rx = a.right - p.x, ty = p.y - a.top, by = a.bottom - p.y;
        if (caught())
        {
            const float gap = trapped.x > 0 ? rx : trapped.x < 0 ? lx : trapped.y > 0 ? by : ty;
            // A leaf packed into both faces of a corner may be pinned on
            // the back wall. A reverse gust parallel to that wall can also
            // peel it free, provided the way out along the tangent is open.
            const float away = -trapped.x * flow.x - trapped.y * flow.y;
            const float clearance = trapped.y ? (flow.x < 0 ? lx : rx) : (flow.y < 0 ? ty : by);
            const float shear = clearance > 8 ? std::abs(trapped.y ? flow.x : flow.y) : 0.F;
            const float pull = std::max(away, .65F * shear + std::min(0.F, away));
            pressure = std::max(0.F, pressure + dt * (pull - m.stick * .57F));
            if (gap > 3.F || pressure > m.stick * snag * .22F)
            {
                trapped = {};
                pressure = 0;
            }
        }
        // Air turns along a facade. Sheltered pieces stay against it until
        // sustained reverse pressure, not a single noisy frame, frees them.
        const float edge = smooth(1.F - (flow.x > 0 ? rx : lx) / 54.F);
        flow.y += edge * std::abs(flow.x) * std::clamp((ty - by) / 48.F, -.65F, .65F);
        flow.x *= 1.F - .57F * edge;
        flow.y *= 1.F - .7F * smooth(1.F - (flow.y > 0 ? by : ty) / 24.F);
        const float force = std::hypot(flow.x, flow.y);
        const float power = smooth((force - m.stick * .7F) / (bag ? 79.F : 92.F));
        const float goal = power * (caught() ? .33F : 1.F);
        billow += (goal - billow) * approach(goal > billow ? 4.1F : 2.9F);
        const float speed = std::hypot(velocity.x, velocity.y);
        bool airborne = height > 0 || rise > 0;
        wait -= dt;
        cooldown -= dt;
        if (!airborne && !caught() && wait <= 0 && force > m.stick + 6 + peel && speed > 5)
        {
            const float h = m.height * std::max(.2F, power) * noise.pick(.55F, 1.48F) / mass;
            rise = std::sqrt(2.F * m.gravity * h);
            airborne = true;
        }
        const float tilt = std::sin(flutter + phase);
        const float slip = caught() ? 0.F : m.slip * smooth((force - m.stick * .81F) / 19.F);
        const float sail = bag ? .72F + .18F * billow : .71F + .24F * std::abs(std::cos(pitch));
        const float lateral = std::sin(yaw * 2.F + .8F * flutter + phase);
        const float vx =
            airborne ? flow.x * sail * exposure + tilt * (leaf ? 11 : 16) * billow : flow.x * slip * exposure;
        const float vy = airborne ? flow.y * .94F + lateral * (leaf ? 24 : 14) * billow : flow.y * slip;
        const float drag = approach(airborne ? m.drag / mass : slip > 0 ? 10.F : 17.F);
        velocity.x = std::lerp(velocity.x, vx, drag);
        velocity.y = std::lerp(velocity.y, vy, drag);
        if (!airborne && slip == 0 && speed < 1) velocity = {};
        // A glancing gust slides along a wall, not back into it every tick.
        if (lx < .1F || rx < .1F)
            if ((lx < .1F ? -velocity.x : velocity.x) > 0 && std::abs(velocity.x) < .4F * std::abs(velocity.y))
                velocity.x = 0;
        if (ty < .1F || by < .1F)
            if ((ty < .1F ? -velocity.y : velocity.y) > 0 && std::abs(velocity.y) < .4F * std::abs(velocity.x))
                velocity.y = 0;
        p.x += velocity.x * dt;
        p.y += velocity.y * dt;
        if (p.x < a.left || p.x >= a.right || p.y < a.top || p.y >= a.bottom)
        {
            if (p.x < a.left || p.x >= a.right)
                trapped = {p.x < a.left ? -1.F : 1.F, 0};
            else
                trapped = {0, p.y < a.top ? -1.F : 1.F};
            p.x = std::clamp(p.x, a.left + pad, a.right - pad);
            p.y = std::clamp(p.y, a.top + pad, a.bottom - pad);
            velocity = {};
            rise = std::min(rise, 0.F);
        }
        if (airborne)
        {
            rise -= dt * m.gravity * (1.F - .21F * tilt * billow);
            height += dt * rise;
            if (height <= 0)
            {
                height = 0;
                velocity.x *= .77F;
                velocity.y *= .72F;
                if (rise < -35 && !caught())
                    rise *= leaf ? -.25F : -.13F;
                else
                {
                    rise = 0;
                    wait = noise.pick(.07F, .28F) + .006F * peel;
                }
            }
            const float roll = unit(speed / 67);
            pitch += dt * spin *
                     ((leaf  ? 6.4F
                       : bag ? 2.52F
                             : 3.67F) +
                      roll * (leaf  ? 9.8F
                              : bag ? 1.1F
                                    : 5.9F)) *
                     (.9F + .21F * tilt);
            yaw += dt * spin * ((leaf ? 4.7F : bag ? .81F : 1.72F) + 2.7F * tilt) * (.31F + .69F * roll);
        }
        else
        {
            pitch += (std::round(pitch / pi) * pi - pitch) * approach(19);
            yaw += dt * spin * unit(speed / 67) * (leaf ? 4.9F : 1.44F);
        }
        flutter += dt * (.8F * billow + (bag ? 6.1F : 8.2F) * unit(speed / 67) + .95F * tilt * billow);
        if (height == 0 && speed == 0 && billow < .008F)
        {
            billow = 0;
            pitch = std::round(pitch / pi) * pi;
        }
        return true;
    }
};

struct Dust
{
    Vec2 p, v;
    float height, rise, age, life, phase, width;
    bool step(float t, float wind, const RaidSpaceBlockerIndex &walls)
    {
        age += dt;
        if (age >= life) return false;
        const auto air = airflow(p, t, wind);
        const float curl = std::sin(phase + age * 6.5F);
        const float drag = approach(width ? 5.6F : 3.7F);
        v.x = std::lerp(v.x, air.x * .7F + 4 * curl, drag);
        v.y = std::lerp(v.y, air.y * .64F + 5 * curl, drag);
        rise = std::lerp(rise, width ? 3.5F + curl * 3 : -14.F, drag);
        height += dt * rise;
        const Vec2 next{p.x + v.x * dt, p.y + v.y * dt};
        if (height < 0 || !walls.hasLineOfSight(p, next)) return false;
        p = next;
        return true;
    }
};

// Local 35x35 native pixel stamp. Resolve crease and ink coverage before
// blending the translucent bag, so overlapping folds never become opaque.
using Ink = std::uint32_t; // AARRGGBB
struct Point
{
    int x, y;
};
struct Stamp
{
    static constexpr int half = 17;
    Ink pixel[35][35]{};

    void put(Point p, Ink c)
    {
        if (std::abs(p.x) <= half && std::abs(p.y) <= half) pixel[p.y + half][p.x + half] = c;
    }
    void line(Point a, Point b, Ink c)
    {
        int dx = std::abs(b.x - a.x), dy = -std::abs(b.y - a.y), err = dx + dy;
        for (;;)
        {
            put(a, c);
            if (a.x == b.x && a.y == b.y) return;
            const int twice = 2 * err;
            if (twice >= dy)
            {
                err += dy;
                a.x += a.x < b.x ? 1 : -1;
            }
            if (twice <= dx)
            {
                err += dx;
                a.y += a.y < b.y ? 1 : -1;
            }
        }
    }
    void fill(std::initializer_list<Point> outline, Ink c, int offset = 0)
    {
        int lo = half, hi = -half;
        for (auto p : outline)
        {
            lo = std::min(lo, p.y);
            hi = std::max(hi, p.y);
        }
        for (int y = lo; y < hi; ++y)
        {
            int xs[16], n = 0;
            Point a = *(outline.end() - 1);
            for (auto b : outline)
            {
                if ((a.y > y) != (b.y > y))
                {
                    const int x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
                    int i = n++;
                    while (i && xs[i - 1] > x)
                    {
                        xs[i] = xs[i - 1];
                        --i;
                    }
                    xs[i] = x;
                }
                a = b;
            }
            for (int j = 1; j < n; j += 2)
                for (int x = xs[j - 1]; x <= xs[j]; ++x)
                    put({x, y + offset}, c);
        }
        Point a = *(outline.end() - 1);
        for (auto b : outline)
        {
            line({a.x, a.y + offset}, {b.x, b.y + offset}, c);
            a = b;
        }
    }
};

Point point(float x, float y)
{
    return {int(std::round(x)), int(std::round(y))};
}

void paper(Stamp &s, const Piece &m)
{
    constexpr Ink stock[][4]{{0xffead8ae, 0xffbba580, 0xff8a8267, 0xff9b3f26},
                             {0xffe7e2d1, 0xffaab4a9, 0xff7c857f, 0xff4d6568},
                             {0xffd5c18e, 0xffac9671, 0xff7a7062, 0xff91532c},
                             {0xffe4e2d2, 0xffafb4ae, 0xff747d80, 0xff456268}};
    const auto &[bright, mid, dark, ink] = stock[m.motif];
    const float ca = std::cos(m.yaw), sa = std::sin(m.yaw), f = m.flutter + m.phase;
    const float bend = unit(m.height * .31F + .25F * m.billow);
    const float pitch = m.pitch + .22F * std::sin(f) * bend;
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float w = std::array{6.8F, 5.7F, 4.6F, 6.1F}[m.motif];
    const float h = std::array{4.9F, 5.1F, 3.7F, 4.1F}[m.motif];
    const float fold = .9F + 2.5F * bend * std::sin(1.6F * f), wave = .52F * std::sin(f);
    auto pt = [&](float x, float y) {
        const float ridge = std::abs(x) * fold + .6F * y * x + 1.2F * x * x * x * bend;
        const float q = x * w * cp - ridge * sp, z = x * w * sp + ridge * cp, b = y * h + x * x * wave;
        return point(q * ca - b * sa, .70F * (q * sa + b * ca) - .72F * z);
    };
    const bool front = cp * .74F - sp * sa * .7F > 0;
    for (float j : {-1.F, 1.F})
    {
        if (sp <= 0) j = -j;
        const std::initializer_list<Point> poly{
            pt(0, -.96F), pt(j * .82F, -1), pt(j, -.73F), pt(j, j > 0 ? 1.F : .87F), pt(j * .54F, .89F), pt(0, 1)};
        s.fill(poly, front ? dark : 0xff37403cU, 1);
        const bool light = (j < 0) != (std::cos(f) * bend > .4F);
        s.fill(poly, front ? (light ? bright : mid) : (light ? mid : dark));
        if (std::abs(cp) > .44F || std::abs(sa) > .7F)
        {
            s.line(pt(0, -.88F), pt(0, .88F), front ? mid : dark);
            if (front)
            {
                s.line(pt(.18F * j, -.51F), pt(.78F * j, -.51F), j < 0 ? ink : dark);
                s.line(pt(.20F * j, .09F), pt(.64F * j, .09F), dark);
                if (j > 0) s.line(pt(.18F, .43F), pt(.53F, .43F), dark);
            }
        }
        s.line(pt(j, -.73F), pt(j * .81F, -1), front ? bright : mid);
        s.line(pt(j * .81F, -1), pt(0, -.96F), front ? bright : mid);
    }
    s.line(pt(.84F, .9F), pt(1.07F, .42F), front ? bright : dark);
}

void leaf(Stamp &s, const Piece &m)
{
    constexpr Ink vein[][4]{{0xfff1b34e, 0xffcd782d, 0xff904627, 0xff673419},
                            {0xfff2ce6f, 0xffd1a140, 0xff99652f, 0xff663d23},
                            {0xffe48949, 0xffb05828, 0xff873920, 0xff5f3829},
                            {0xffe5b75c, 0xffb08135, 0xff875729, 0xff68422c}};
    const auto &[gleam, rust, brown, stem] = vein[m.motif];
    const float a = m.yaw + .11F * std::sin(m.flutter), u = std::cos(a), v = std::sin(a);
    const float span = std::array{4.F, 3.4F, 4.5F, 3.1F}[m.motif];
    const float w = std::array{2.45F, 2.35F, 1.58F, 1.65F}[m.motif];
    const float cp = std::cos(m.pitch), sp = std::sin(m.pitch);
    auto pt = [&](float t, float y) {
        const float x = t * span, b = y * w * cp + .53F * t * t, z = y * w * sp + .4F * t;
        return point(x * u - v * b, (x * v + u * b) * .78F - .71F * z);
    };
    s.line(pt(-1.25F, .35F), pt(-.33F, 0), stem);
    s.fill({pt(-.8F, 0), pt(-.39F, -.72F), pt(-.37F, -.48F), pt(.08F, -1), pt(.52F, -.46F), pt(1, 0),
            pt(.43F, .56F), pt(.22F, .48F), pt(.09F, .96F), pt(-.47F, .65F)},
           cp > .1F ? rust : brown);
    s.fill({pt(-.81F, 0), pt(.1F, -.95F), pt(.88F, 0), pt(0, .12F)}, cp > .3F ? gleam : rust);
    s.line(pt(-.64F, 0), pt(.16F, .12F), cp > .3F ? brown : stem);
    if (sp > 0) s.put(pt(.93F, .02F), gleam);
}

void bag(Stamp &s, const Piece &m)
{
    const float lift = unit(.04F + .52F * m.billow + std::min(m.height / 21.F, .52F));
    const float f = m.flutter + m.phase;
    const float a = .40F * std::sin(m.yaw) + .72F * std::sin(m.pitch) * lift -
                    .75F * std::clamp(m.velocity.x / 80.F, -1.F, 1.F) * lift;
    const float ca = std::cos(a), sa = std::sin(a);
    const float sway = std::sin(1.42F * f) * lift, shear = std::cos(f) * lift, b = 1.6F * sway;
    const bool tan = m.motif % 2 != 0;
    auto pt = [&](float t, float v) {
        float x = t * (.92F - .07F * lift) + .18F * shear * v + .085F * lift * v;
        float y = v * (.45F + .62F * lift) + t * .12F * sway;
        if (tan)
        {
            x *= .88F;
            y = y * .82F + .12F * x;
        }
        return point(ca * x - sa * y, sa * x + ca * y - 2.4F * lift);
    };
    const Ink shade = tan ? 0xa996886d : 0xad619195, lower = tan ? 0xc4b5a38c : 0xcb80a8a7;
    const Ink film = tan ? 0x9dddd0bb : 0xb09ccfce, pearl = tan ? 0xcce4d8c6 : 0xd7c4e5de;
    const Ink bright = tan ? 0xc1f8ebe2 : 0xd3ddefe3, seam = tan ? 0xb5a38a74 : 0xb8689094;
    for (float j : {-1.F, 1.F})
    {
        const float h = 1.4F * j * shear;
        for (float d : {0.F, j})
        {
            const auto c = d ? lower : pearl;
            Point from = pt(j * 2 + d, -2);
            for (auto to : {pt(j * 3 + b + d, -9 + h), pt(j * 6 + b + d, -11 + h), pt(j * 8 + b + d, -9 + h),
                            pt(j * 7 + d, -2)})
            {
                s.line(from, to, c);
                from = to;
            }
        }
    }
    s.fill({pt(-8, -6), pt(-3, -4), pt(2, -4), pt(7, -6), pt(9, -1), pt(10, 2 + b), pt(8, 7), pt(5, 8), pt(-1, 8),
            pt(-8, 7), pt(-9, 4), pt(-10, 2), pt(-9, -2)},
           lower);
    s.fill({pt(-8, -6), pt(-3, -4), pt(3, -4), pt(7, -6), pt(7, -2), pt(9, 1 + b), pt(6, 6), pt(-1, 7), pt(-6, 5),
            pt(-8, 2)},
           film);
    s.fill({pt(-8, -5), pt(-4, -3), pt(-2 + b, 2), pt(3, 5), pt(-4, 4 + b), pt(-7, 2)}, pearl);
    s.fill({pt(-8, 5), pt(-1, 7), pt(6, 5 + b), pt(9, 1), pt(8, 7), pt(2, 8)}, shade);
    s.line(pt(-8, -4), pt(-9, -1), bright);
    s.line(pt(6, -5), pt(4, -2), pearl);
    s.line(pt(4, -2), pt(5 + b, 1), pearl);
    s.line(pt(-7, 6), pt(3, 7), pearl);
    s.line(pt(-6, -4), pt(-2, -2), seam);
    s.line(pt(1, -2), pt(1 + b, 1), lower);
    s.line(pt(-6, 1), pt(-3 + b, 3), bright);
    if (lift < .42F) s.line(pt(-9, 4), pt(2, 5), seam);
}

struct Batch
{
    SDL_Renderer *renderer;
    Limits clip{};
    std::array<SDL_Vertex, 1536> vertices;
    int used{};

    explicit Batch(SDL_Renderer *r) : renderer(r) {}

    void flush()
    {
        if (!used) return;
        // Keep one-pixel strips alive in the software renderer at optic scales.
        static constexpr auto order = [] {
            std::array<int, 1536> values{};
            for (int i = 0; i < int(values.size()); ++i)
                values[i] = i;
            return values;
        }();
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), used, order.data(), used);
        used = 0;
    }

    void strip(int x, int y, int w, Ink c)
    {
        if (y < clip.top || y + 1 > clip.bottom) return;
        const float l = std::max(float(x), clip.left), r = std::min(float(x + w), clip.right);
        if (r <= l || !(c >> 24)) return;
        if (used == int(vertices.size())) flush();
        const SDL_FColor tint{float(c >> 16 & 255) / 255.F, float(c >> 8 & 255) / 255.F, float(c & 255) / 255.F,
                              float(c >> 24) / 255.F};
        auto *a = vertices.data() + used;
        a[0] = {{l, float(y)}, tint, {}};
        a[1] = {{r, float(y)}, tint, {}};
        a[2] = {{r, float(y + 1)}, tint, {}};
        a[3] = a[0];
        a[4] = a[2];
        a[5] = {{l, float(y + 1)}, tint, {}};
        used += 6;
    }

    void shadow(const Piece &m)
    {
        const Point center = point(m.p.x + .19F * m.height + 1, m.p.y + 1 + .1F * m.height);
        const float r = m.m.radius * .75F;
        const int w = std::max(2, int(std::round(r - .07F * m.height)));
        const int h = std::max(1, int(std::round(.42F * r - .04F * m.height)));
        const Ink ink = 0x0c1314U | (Ink(139.F / (1.F + m.height * .083F)) << 24);
        for (int i = -h; i <= h; ++i)
        {
            const int dx = int(w * std::sqrt(1.F - float(i * i) / ((h + .5F) * (h + .5F))));
            strip(center.x - dx, center.y + i, 2 * dx + 1, ink);
        }
        if (m.height < 2) strip(center.x - w + 1, center.y + 1, w * 2 - 1, 0x360a1114);
    }

    void sprite(const Piece &m)
    {
        Stamp s{};
        if (m.kind == Kind::Paper)
            paper(s, m);
        else if (m.kind == Kind::Bag)
            bag(s, m);
        else
            leaf(s, m);
        const auto center = point(m.p.x, m.p.y - muzzle_smoke::projection * m.height);
        const int radius = m.kind == Kind::Bag ? 17 : m.kind == Kind::Paper ? 12 : 7;
        for (int y = -radius; y <= radius; ++y)
        {
            const auto &row = s.pixel[17 + y];
            for (int x = -radius; x <= radius;)
            {
                const int start = x;
                const Ink c = row[17 + x++];
                if (!c) continue;
                while (x <= radius && row[17 + x] == c)
                    ++x;
                strip(center.x + start, center.y + y, x - start, c);
            }
        }
    }

    void haze(const Dust &d)
    {
        const auto center = point(d.p.x, d.p.y - muzzle_smoke::projection * d.height);
        const float u = d.age / d.life;
        const float fade = smooth(d.age / .12F) * (1 - smooth((u - .15F) / .85F));
        if (!d.width)
        {
            strip(center.x, center.y, 1, 0xd3bd97U | (Ink(145 * fade) << 24));
            return;
        }
        // Two soft, sheared lobes with fine grains. No translucent billboard.
        const float curl = std::sin(d.phase + 2.6F * d.age);
        const int rx = int(3 + d.width * (.17F + 1.72F * u)), ry = int(2 + 6.7F * u);
        for (int i = -ry; i <= ry; ++i)
        {
            const float t = float(i) / (ry + .35F), gain = 1 - t * t;
            const int span = int(rx * gain), x = center.x + int(curl * t * rx * .51F);
            for (int j = 0; j < 3; ++j)
            {
                const int w = (span * (4 - j)) / 4;
                strip(x - w - j, center.y + i, 2 * w + 1, 0xbfa582U | (Ink((7 + j * 4) * gain * fade) << 24));
            }
            if (i % 2 == 0)
                strip(x - span - 1, center.y + int(i * .45F + curl * ry), span + 1,
                      0xc2ab8aU | (Ink(13 * gain * fade) << 24));
        }
    }
};

struct VisiblePiece
{
    const Piece *item;
    Limits bounds;
    float order;
};
} // namespace

struct VfxWind::State
{
    std::string key;
    std::vector<Piece> items;
    std::vector<Dust> dust;
    std::vector<std::size_t> nearby;
    Noise rng;
    float time{}, carry{}, liftDelay{};
    bool authored{}, populated{};

    explicit State(std::string_view id) : key(id), rng{spaceSeed(id)}
    {
        items.reserve(kLimit);
        dust.reserve(kDustLimit);
    }

    void scatter(Rect area, const RaidSpaceBlockerIndex &walls)
    {
        const auto size = walls.worldSize();
        const Limits bounds{std::max(0.F, area.position.x - 192), std::max(0.F, area.position.y - 192),
                            std::min(size.x, area.position.x + area.size.x + 192),
                            std::min(size.y, area.position.y + area.size.y + 192)};
        if (bounds.left >= bounds.right || bounds.top >= bounds.bottom) return;
        std::erase_if(items, [&](const Piece &m) { return !bounds.accepts(m.p); });
        const auto target = std::size_t(std::clamp(area.size.x * area.size.y / 17000.F, 12.F, float(kLimit)));
        Limits camera{0, 0, size.x, size.y};
        camera.intersect({{area.position.x - 36, area.position.y - 80}, {area.size.x + 72, area.size.y + 160}});
        // Replenish only out of view. A snap to a remote region repopulates
        // locally. Drawing a magnified view never feeds back into this pool.
        const bool first = !populated || items.empty();
        for (int attempt = 0; items.size() < target && attempt < (first ? 160 : 6); ++attempt)
        {
            const auto &zone = first && attempt % 4 ? camera : bounds;
            Vec2 p{rng.pick(zone.left, zone.right), rng.pick(zone.top, zone.bottom)};
            if (!first && camera.accepts(p)) continue;
            const auto n = unsigned(rng.pick(0, 12));
            const auto kind = n < 8 ? Kind::Leaf : n < 11 ? Kind::Paper : Kind::Bag;
            if (!room(p, material(kind).radius, 14, walls, nearby).accepts(p)) continue;
            const unsigned motif = unsigned(rng.pick(0, 4));
            items.emplace_back(Seed{kind, p, motif}, rng.s);
        }
        populated = true;
    }

    void lift(Piece &m)
    {
        if (dust.size() + 12 > kDustLimit || liftDelay > 0 || m.cooldown > 0 || m.height > 1.F || m.caught() ||
            std::abs(m.velocity.x) < 39)
            return;
        liftDelay = rng.pick(.16F, .36F);
        m.cooldown = rng.pick(3.7F, 5.9F);
        for (int i = 0; i < 12; ++i)
        {
            const float w = i < 4 ? rng.pick(7, 15) : 0;
            dust.push_back({m.p,
                            {m.velocity.x * rng.pick(.2F, .86F), m.velocity.y * .5F + rng.pick(-7, 7)},
                            0,
                            rng.pick(8, 28),
                            0,
                            w ? rng.pick(.68F, 1.27F) : rng.pick(.41F, .9F),
                            rng.pick(0, 2 * pi),
                            w});
        }
    }

    // Step once, retaining order so that deaths never reshuffle later seeds.
    template <class T, class Step> static void advanceLive(std::vector<T> &pool, Step step)
    {
        auto kept = pool.begin();
        for (auto it = pool.begin(); it != pool.end(); ++it)
        {
            if (!step(*it)) continue;
            if (kept != it) *kept = std::move(*it);
            ++kept;
        }
        pool.erase(kept, pool.end());
    }

    void tick(float wind, const RaidSpaceBlockerIndex &walls)
    {
        time += dt;
        liftDelay -= dt;
        advanceLive(dust, [&](Dust &d) { return d.step(time, wind, walls); });
        advanceLive(items, [&](Piece &m) {
            if (!m.step(time, wind, walls, nearby)) return false;
            lift(m);
            return true;
        });
    }
};

VfxWind::VfxWind() = default;
VfxWind::~VfxWind() = default;
VfxWind::VfxWind(VfxWind &&) noexcept = default;
VfxWind &VfxWind::operator=(VfxWind &&) noexcept = default;
void VfxWind::clear() noexcept
{
    state_.reset();
}

void VfxWind::reset(std::string_view space, std::span<const Seed> seeds)
{
    clear();
    if (space.empty()) return;
    state_ = std::make_unique<State>(space);
    state_->authored = true;
    for (auto seed : seeds)
    {
        if (state_->items.size() == kLimit) break;
        if (!finitePoint(seed.ground)) continue;
        state_->items.emplace_back(seed, 9153U + 91U * unsigned(state_->items.size()));
    }
}

void VfxWind::advance(std::string_view space, float seconds, float meanWind, Rect region,
                      const RaidSpaceBlockerIndex &walls)
{
    if (space.empty())
    {
        clear();
        return;
    }
    if (state_ && state_->key != space) clear();
    if (!std::isfinite(seconds) || seconds <= 0 || !valid(region)) return;
    if (!state_) state_ = std::make_unique<State>(space);
    auto &s = *state_;
    if (!s.authored) s.scatter(region, walls);
    const float wind = std::isfinite(meanWind) ? std::clamp(meanWind, -48.F, 48.F) : 0.F;
    s.carry += std::min(seconds, .1F);
    while (s.carry >= dt)
    {
        s.carry -= dt;
        s.tick(wind, walls);
    }
}

void VfxWind::draw(SDL_Renderer *r, Rect view, const RaidSpaceBlockerIndex &walls,
                   const std::function<bool(Vec2)> &visible) const
{
    if (!r || !state_ || !valid(view)) return;
    SDL_BlendMode mode{};
    SDL_GetRenderDrawBlendMode(r, &mode);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    Batch batch(r);
    std::vector<std::size_t> nearby;
    auto clip = [&](Vec2 p) {
        auto area = room(p, 0, 80, walls, nearby);
        area.intersect(view);
        area.left = std::ceil(area.left);
        area.top = std::ceil(area.top);
        area.right = std::floor(area.right);
        area.bottom = std::floor(area.bottom);
        return area;
    };
    auto shown = [&](Vec2 p) {
        return p.x >= view.position.x && p.y >= view.position.y && p.x < view.position.x + view.size.x &&
               p.y < view.position.y + view.size.y && (!visible || visible(p));
    };
    std::array<VisiblePiece, kLimit> order;
    std::size_t n{};
    for (const auto &m : state_->items)
    {
        if (!shown(m.p)) continue;
        batch.clip = clip(m.p);
        if (!batch.clip.accepts(m.p)) continue;
        batch.shadow(m);
        order[n++] = {&m, batch.clip, m.p.y + .52F * m.height};
    }
    for (const auto &d : state_->dust)
    {
        if (!shown(d.p)) continue;
        batch.clip = clip(d.p);
        if (batch.clip.accepts(d.p)) batch.haze(d);
    }
    std::sort(order.begin(), order.begin() + n, [](const auto &a, const auto &b) { return a.order < b.order; });
    for (std::size_t i = 0; i < n; ++i)
    {
        batch.clip = order[i].bounds;
        batch.sprite(*order[i].item);
    }
    batch.flush();
    SDL_SetRenderDrawBlendMode(r, mode);
}

std::size_t VfxWind::count() const noexcept
{
    return state_ ? state_->items.size() : 0;
}
std::size_t VfxWind::dustCount() const noexcept
{
    return state_ ? state_->dust.size() : 0;
}
VfxWind::Sample VfxWind::sample(std::size_t index) const noexcept
{
    if (!state_ || index >= state_->items.size()) return {};
    const auto &m = state_->items[index];
    return {m.kind, m.p, m.height, m.caught()};
}
