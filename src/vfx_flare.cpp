#include "vfx_flare.h"

#include "muzzle_smoke_motion.h"
#include "raid_space_spatial_index.h"
#include "throwable_types.h"
#include "texture.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace
{
constexpr float step = 1.F / 120.F;
constexpr float tau = 6.28318531F;
float square(float x)
{
    return x * x;
}
float smooth(float x)
{
    x = std::clamp(x, 0.F, 1.F);
    return x * x * (3.F - 2.F * x);
}
int pixel(float x)
{
    return static_cast<int>(std::round(x));
}
float bell(float x, float width)
{
    return std::exp(-square(x / width));
}
Vec2 shift(Vec2 p, float x, float y)
{
    return {p.x + x, p.y + y};
}
struct Random
{
    std::uint32_t seed;
    float operator()(float low = 0, float high = 1)
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return std::lerp(low, high, float(seed >> 8) / 16777216.F);
    }
};

struct Sprite
{
    struct Mark
    {
        Vec2 point;
        int size;
        SDL_Color color;
    };
    std::vector<Mark> ink;

    void stamp(Vec2 p, int size, float r, float g, float b, float a = 1.F)
    {
        if (a < .012F) return;
        const auto channel = [](float v) { return static_cast<Uint8>(v >= 255 ? 255 : v + .5F); };
        ink.push_back(
            {{std::round(p.x), std::round(p.y)}, size, {channel(r), channel(g), channel(b), channel(a * 255)}});
    }
    void stick(Vec2 p, float angle, float level)
    {
        const float c = std::cos(angle), s = std::sin(angle), heat = std::min(1.F, level);
        for (int i = 0; i <= 14; ++i)
        {
            const auto q = shift(p, -i * c, i * s);
            stamp(shift(q, 0, 2), 2, 18, 16, 15, .34F);
            for (int k = -2; k <= 2; ++k)
            {
                const auto v = shift(q, -k * s, -k * c);
                if (std::abs(k) == 2 || i == 14)
                    stamp(v, 1, 18, 18, 19);
                else if (i == 3 || i == 11)
                    stamp(v, 1, 61 + 134 * heat, 62 + 110 * heat, 59 + 59 * heat);
                else if (i < 2)
                    stamp(v, 1, 64 + 174 * heat, 65 + 54 * heat, 62 + 29 * heat);
                else if (k == 1)
                    stamp(v, 1, 93 + 133 * heat, 46 + 91 * heat, 39);
                else if (!k)
                    stamp(v, 1, 59 + 78 * heat, 25 + 18 * heat, 28);
                else
                    stamp(v, 1, 47 + 30 * heat, 26, 23);
            }
        }
    }

    // One tightly cropped streaming tile. Avoid one checked triangle and
    // four wall queries per smoke pixel. Only nearby faces need clipping.
    mutable Texture tile;
    mutable std::vector<SDL_Color> pixels;
    void render(SDL_Renderer *r, Vec2 point, const RaidSpaceBlockerIndex &walls,
                const VfxFlare::Visible &visible) const
    {
        if (!r || ink.empty() || !visible || !visible(point)) return;
        int left = static_cast<int>(ink.front().point.x), right = left,
            top = static_cast<int>(ink.front().point.y), bottom = top;
        for (const auto &m : ink)
        {
            const int x = static_cast<int>(m.point.x), y = static_cast<int>(m.point.y);
            left = std::min(left, x);
            right = std::max(right, x + m.size);
            top = std::min(top, y);
            bottom = std::max(bottom, y + m.size);
        }
        const int width = right - left, height = bottom - top;
        if (width <= 0 || height <= 0 || width > 336 || height > 224) return;
        if (!tile.valid())
        {
            tile = Texture{SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, 336, 224)};
            if (!tile.valid()) return;
            SDL_SetTextureBlendMode(tile.get(), SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tile.get(), SDL_SCALEMODE_NEAREST);
        }
        std::vector<std::size_t> nearby;
        walls.queryCandidateIndices({{float(left), float(top)}, {float(width), float(height)}}, nearby);
        const bool clip = std::any_of(nearby.begin(), nearby.end(), [&](auto i) {
            const Rect b = walls.blockerBounds(i);
            return b.position.x < right && b.position.x + b.size.x > left && b.position.y < bottom &&
                   b.position.y + b.size.y > top;
        });
        pixels.assign(width * height, SDL_Color{});
        auto *rgba = pixels.data();
        const auto over = [](SDL_Color &dst, SDL_Color src) {
            if (!dst.a || src.a == 255)
            {
                dst = src;
                return;
            }
            const int old = dst.a * (255 - src.a), a = src.a * 255 + old;
            const auto blend = [&](int c, int d) { return Uint8((c * src.a * 255 + d * old + a / 2) / a); };
            dst = {blend(src.r, dst.r), blend(src.g, dst.g), blend(src.b, dst.b), Uint8((a + 127) / 255)};
        };
        for (const auto &m : ink)
        {
            const auto p = m.point;
            if (!visible(shift(p, m.size * .5F, m.size * .5F))) continue;
            for (int y = 0; y < m.size; ++y)
                for (int x = 0; x < m.size; ++x)
                {
                    if (clip && !walls.hasLineOfSight(point, shift(p, x + .5F, y + .5F))) continue;
                    over(rgba[(static_cast<int>(p.y) - top + y) * width + static_cast<int>(p.x) - left + x],
                         m.color);
                }
        }
        const SDL_Rect rect{0, 0, width, height};
        const SDL_FRect src{0, 0, float(width), float(height)},
            dst{float(left), float(top), float(width), float(height)};
        if (SDL_UpdateTexture(tile.get(), &rect, pixels.data(), width * 4))
            SDL_RenderTexture(r, tile.get(), &src, &dst);
    }
};

struct Spark
{
    Vec2 p, velocity;
    float z, vz, age, life;
    bool bounced{};
};
struct Knot
{
    float age, life, x, vx, vz, phase, level;
};
struct Fold
{
    muzzle_smoke::Motion m;
    float age, life, radius, phase, side, weight, rise;
};

struct Core
{
    static constexpr int w = 49, h = 49;
    float field[h][w]{};

    void knot(float x, float y, float width, float theta, float value)
    {
        const float c = std::cos(theta), s = std::sin(theta);
        for (int j = std::max(0, pixel(y) + 29); j <= std::min(h - 1, pixel(y) + 41); ++j)
            for (int i = std::max(0, pixel(x) + 18); i <= std::min(w - 1, pixel(x) + 30); ++i)
            {
                const float dx = i - 24 - x, dy = j - 35 - y;
                const float u = (dx * c + dy * s) / (width * 1.38F + .54F);
                const float v = (-dx * s + dy * c) / (width * .86F + .38F);
                const float f = 1 - u * u - v * v * (1 + .34F * u);
                if (f > 0) field[j][i] += value * std::pow(f, 1.35F);
            }
    }

    void paint(Sprite &sprite, Vec2 p) const
    {
        constexpr float cuts[]{.105F, .25F, .43F, .77F, 1.12F, 1.64F};
        constexpr int tones[][3]{{239, 110, 27},  {255, 153, 38},  {255, 201, 67}, {255, 229, 119},
                                 {255, 249, 196}, {255, 255, 240}, {255, 255, 255}};
        // Separable, compact bloom from the moving white knots only.
        float row[h][w]{};
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (field[y][x] > .001F)
                    for (int i = std::max(0, x - 6); i <= std::min(w - 1, x + 6); ++i)
                        row[y][i] += std::min(1.F, field[y][x] * .44F) * (7 - std::abs(i - x)) / 49.F;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto q = shift(p, float(x - 24), float(y - 35));
                const float e = field[y][x];
                if (e < .24F)
                {
                    float glow = 0;
                    for (int j = std::max(0, y - 6); j <= std::min(h - 1, y + 6); ++j)
                        glow += row[j][x] * (7 - std::abs(j - y)) / 49.F;
                    sprite.stamp(q, 1, 255, 173, 81, glow * 1.8F);
                }
                if (e < .002F) continue;
                const auto &rgb =
                    tones[std::lower_bound(std::begin(cuts), std::end(cuts), e) - std::begin(cuts)];
                sprite.stamp(q, 1, float(rgb[0]), float(rgb[1]), float(rgb[2]), e * 4.2F);
            }
    }
};
} // namespace

float VfxFlare::power(double elapsed, double duration) noexcept
{
    if (!(elapsed >= .058 && elapsed < duration) || !std::isfinite(duration)) return 0;
    const float t = static_cast<float>(elapsed), left = static_cast<float>(duration - elapsed);
    const float flutter = 1 + .027F * std::sin(14.8F * t) + .021F * std::sin(21.4F * t + 1.3F) +
                          .012F * std::sin(43.1F * t + std::sin(4.3F * t));
    // Preserve real time for the first flare and the three dying pulses.
    // Only the steady burn stretches from the short preview to the game TTL.
    const float scale = std::min(1.F, float(duration / 3.2));
    const float tail = left / scale;
    const float base = smooth((t - .058F) / .105F) * smooth((tail - 1.32F) / 1.36F);
    return flutter * smooth(tail / .25F) *
           (base + .37F * bell(t - .21F, .077F) + .42F * bell(tail - 1.40F, .144F) +
            .265F * bell(tail - .97F, .089F) + .176F * bell(tail - .38F, .161F));
}

struct VfxFlare::State
{
    Vec2 origin{};
    std::string id;
    double elapsed{}, duration{};
    int tick{};
    bool expired{};
    Random rng{25265};
    float budget{};
    std::vector<Spark> sparks;
    std::vector<Knot> knots;
    std::vector<Fold> smoke;
    std::vector<std::size_t> candidates;
    Sprite sprite;

    void advance(float wind, const RaidSpaceBlockerIndex &walls)
    {
        const float t = ++tick * step;
        for (auto &s : sparks)
        {
            s.age += step;
            const auto before = s.p;
            s.velocity.x += (wind * .50F * std::min(1.F, s.age * 4) - s.velocity.x) * step * 1.67F;
            s.velocity.y *= 1 - step * 1.8F;
            s.vz -= step * 458;
            s.p = shift(s.p, s.velocity.x * step, s.velocity.y * step);
            if (!walls.hasLineOfSight(before, s.p)) s.life = 0;
            s.z += s.vz * step;
            if (s.z < 0)
            {
                if (s.bounced || s.vz > -46) s.life = 0;
                s.bounced = true;
                s.z = 0;
                s.vz *= -.26F;
                s.velocity.x *= .51F;
                s.velocity.y *= .55F;
                s.life = std::min(s.life, s.age + .15F);
            }
        }
        std::erase_if(sparks, [](const Spark &s) { return s.age >= s.life; });
        for (auto &k : knots)
            k.age += step;
        std::erase_if(knots, [](const Knot &k) { return k.age >= k.life; });
        for (auto &f : smoke)
        {
            f.age += step;
            auto &m = f.m;
            const auto before = m.ground;
            const auto air = muzzle_smoke::air(m.ground, t, wind);
            const float spread = smooth((f.age - .04F) / .63F);
            const float roll = std::sin(2.75F * f.age + 1.68F * f.phase) * f.side;
            const float eddy =
                std::sin(.097F * m.height - 2.82F * t) + .49F * std::sin(.21F * m.height + 2.07F * t + .8F);
            const float ux = air.x * (.12F + .84F * spread) + (17 * eddy + 15 * roll) * spread;
            const float uy = air.y * (.10F + .49F * spread) + 3 * roll;
            m.velocity.x += (ux - m.velocity.x) * 4.65F * step;
            m.velocity.y += (uy - m.velocity.y) * 4.65F * step;
            m.rise += (f.rise + 6 * spread * std::cos(f.phase + f.age * 3.9F) - m.rise) * 4.65F * step;
            m.height += m.rise * step;
            m.ground = shift(before, m.velocity.x * step, m.velocity.y * step);
            muzzle_smoke::constrain(m, before, origin, walls, candidates);
        }
        std::erase_if(smoke, [](const Fold &f) { return f.age >= f.life; });
        if (expired) return;

        const float level = power(t, duration);
        const float flow = std::pow(level, .58F);
        const float wobble = .86F * std::sin(12.63F * t + std::sin(11.2F * t)) + .37F * std::sin(31 * t);
        if (level > .008F && knots.size() < kKnots && rng() < std::min(.97F, 1.28F * flow))
            knots.push_back({0, rng(.094F, .173F), rng(-1, 1), rng(-29, 78) + wobble * 21,
                             rng(57, 178) * (.48F + .52F * flow), rng(0, tau), rng(.80F, 1.14F) * flow});
        const float puff = std::max(0.F, std::sin(10.17F * t + .94F * std::sin(t * 19)));
        budget += (52 + 43 * square(puff * puff * puff) + 146 * bell(t - .161F, .079F)) * flow * step;
        if (budget >= 1)
        {
            budget -= 1;
            if (sparks.size() < kSparks)
            {
                const bool wide = rng() < .46F;
                const float vx = wide ? (rng() < .5F ? -1 : 1) * rng(93, 155) : rng(-116, 131);
                const float gain = .60F + .40F * flow;
                sparks.push_back({origin,
                                  {(vx + wobble * 13) * gain, rng(-55, 57)},
                                  3,
                                  (wide ? rng(41, 123) : rng(135, 233)) * gain,
                                  0,
                                  wide ? rng(.34F, .84F) : rng(.24F, .53F)});
            }
        }
        const float tail = .28F * smooth((1.81F - static_cast<float>(duration - t)) / 1.31F);
        if (tick % 6 || level + tail <= .004F || smoke.size() + 2 > kSmoke) return;
        const float phase = 3.71F * t + .56F * std::sin(4 * t) + .53F * std::sin(1.5F * t);
        const float fuel = (.81F + .27F * std::sin(5.5F * t) + .22F * std::sin(12.9F * t + .9F)) *
                           std::min(1.18F, std::pow(level, .64F) + tail);
        for (float side : {-1.F, 1.F})
        {
            const float edge = .5F + .5F * std::sin(4.6F * t + side * 1.62F);
            const float heat = std::min(1.F, level);
            muzzle_smoke::Motion m{shift(origin, side * .84F, 0),
                                   {side * (4 + edge * 8) + 4 * std::sin(phase), 0},
                                   3 + 4 * heat,
                                   52 + 40 * heat + rng(-9, 10),
                                   0};
            smoke.push_back({m, 0, rng(2.04F, 2.57F), rng(8.3F, 13.7F) + 3.2F * edge, phase + .27F * side, side,
                             fuel * (.23F + .26F * edge) * rng(.8F, 1.14F), 43 + edge * 9});
        }
    }

    // Integrate curls at half resolution, then quantize the density and
    // sample the lit rim. The same ink is used by both cameras.
    void plume(float wind, float level)
    {
        if (smoke.empty()) return;
        constexpr int w = 164, h = 96;
        float density[h][w]{};
        int left = w, right = 0, top = h, bottom = 0;
        const auto deposit = [&](float x, float y, float a, float b, float angle, float weight) {
            const float c = std::cos(angle), s = std::sin(angle);
            const int r = static_cast<int>(std::ceil(std::max(a, b)));
            const int x0 = std::max(0, pixel(x) - r), x1 = std::min(w - 1, pixel(x) + r);
            const int y0 = std::max(1, pixel(y) - r), y1 = std::min(h - 2, pixel(y) + r);
            left = std::min(left, x0);
            right = std::max(right, x1);
            top = std::min(top, y0);
            bottom = std::max(bottom, y1);
            const float ux = c / a, uy = s / a, vx = -s / b, vy = c / b;
            for (int j = y0; j <= y1; ++j)
            {
                float u = (x0 - x) * ux + (j - y) * uy, v = (x0 - x) * vx + (j - y) * vy;
                for (int i = x0; i <= x1; ++i, u += ux, v += vx)
                {
                    const float hot = 1 - u * u - v * v;
                    if (hot > 0) density[j][i] += hot * hot * weight;
                }
            }
        };
        for (const auto &f : smoke)
        {
            const auto p = f.m.projected();
            const float x = w / 2 + (p.x - origin.x) * .5F, y = 75 + (p.y - origin.y) * .5F;
            const float a = f.age, u = a / f.life, spread = 1 - std::exp(-a * 1.78F);
            const float r = (2.5F + f.radius * spread + 5.8F * u * u) * .5F;
            const float amp = f.weight * smooth((1 - u) / .54F) * (.55F + .45F * smooth(a / .14F)) /
                              std::pow(1 + .94F * a, 1.33F);
            const float angle = f.phase + 2.57F * a * f.side;
            const float tilt =
                -tau / 4 + std::clamp(wind * .018F, -.83F, .83F) * spread + .39F * std::sin(angle);
            deposit(x, y, r * (1.02F + .6F * std::exp(-a * 4)), r * (.78F + .21F * u), tilt, amp);
            const float dx = .94F * r * spread * std::cos(angle), dy = .94F * r * spread * std::sin(angle);
            deposit(x + dx, y + dy, .94F * r, .42F * r, angle + .225F * tau, amp * 1.18F);
            if (a > .24F)
                deposit(x - 1.19F * dx, y - .92F * dy, .85F * r, .25F * r, angle + .305F * tau,
                        amp * .69F * smooth((a - .24F) / .51F));
        }
        for (int j = top; j <= bottom; ++j)
            for (int i = left; i <= right; ++i)
            {
                const float d = density[j][i];
                if (d < .010F) continue;
                const float opacity = std::min(.84F, 1 - std::exp(-1.25F * d));
                const float x = float(i * 2 - w), y = float(j * 2 - 150);
                const float edge = std::clamp((density[j + 1][i] - density[j - 1][i]) * .81F, -.20F, .16F);
                const float light = std::min(1.F, level) *
                                    std::min(1.F, .25F + 1 / (1 + square(x / 51) + square(y / 56)) + edge);
                const float pearl = 1 - .09F * std::min(1.F, d);
                sprite.stamp(shift(origin, x, y), 2, (77 + 186 * light) * pearl, (91 + 166 * light) * pearl,
                             (111 + 111 * light) * pearl,
                             opacity * .31F + .69F * std::round(opacity * 12) / 12);
            }
    }

    void prepare(float wind)
    {
        const float t = tick * step;
        const float level = expired ? 0.F : power(t, duration);
        sprite.ink.clear();
        plume(wind, level);
        if (!expired) sprite.stick(origin, .24F, level);
        for (const auto &s : sparks)
        {
            const float q = s.age / s.life;
            const float heat = 1 - smooth(q);
            const int n = std::clamp(pixel(std::hypot(s.velocity.x, s.velocity.y - s.vz) * .023F), 1, 7);
            for (int i = n; i >= 0; --i)
            {
                const float f = float(i) / n;
                const auto p = shift(s.p, -.017F * f * s.velocity.x, -s.z - .017F * f * (s.velocity.y - s.vz));
                const float hot = heat * (1 - .6F * f);
                sprite.stamp(p, 1, 255, 88 + 170 * hot, 23 + 192 * hot * hot, (1 - q * q) * (1 - .86F * f));
            }
        }
        if (knots.empty() && level < .004F) return;
        Core core;
        if (level > .004F)
        {
            core.knot(0, 0, level > .34F ? 3.F : level > .12F ? 2.F : 1.F, -.29F, 2.6F * std::pow(level, .66F));
            for (int j = 1; j <= 8; ++j)
            {
                const float birth = t - j * .009F, powerAtBirth = power(birth, duration);
                if (powerAtBirth < .01F) continue;
                const float lean = .38F + .23F * std::sin(15 * birth) + .21F * std::sin(29 * birth + .32F);
                const float lift = 1.26F + .30F * std::sin(28 * birth) + .12F * std::sin(47 * birth);
                core.knot(lean * j + wind * j * j * .00028F,
                          -lift * j * std::min(1.F, std::pow(powerAtBirth, .37F)),
                          j <= 3 && powerAtBirth > .38F ? 3.F
                          : j < 6                       ? 2.F
                                                        : 1.F,
                          std::atan2(-lift, lean), std::pow(powerAtBirth, .68F) * (1 - j * .098F));
            }
        }
        for (const auto &k : knots)
        {
            const float q = k.age / k.life;
            const float bend = std::sin(k.phase + q * 3.85F) * q * 1.6F;
            core.knot(k.x + k.vx * k.age + wind * k.age * q * .37F + bend, -1 - k.vz * k.age * (1 - .27F * q),
                      std::max(1.F, (3.27F - 2.42F * q) * std::min(1.F, .56F + k.level * .44F)),
                      std::atan2(-k.vz, k.vx), k.level * (1 - q * q) * 1.09F);
        }
        core.paint(sprite, origin);
    }
};

VfxFlare::VfxFlare() = default;
VfxFlare::~VfxFlare() = default;
bool VfxFlare::active() const noexcept
{
    return state_ != nullptr;
}
void VfxFlare::clear()
{
    state_.reset();
}
VfxFlare::Counts VfxFlare::counts() const noexcept
{
    return state_ ? Counts{state_->sparks.size(), state_->knots.size(), state_->smoke.size()} : Counts{};
}

void VfxFlare::sync(const ThrownIlluminationSource *source, float dt, float wind,
                    const RaidSpaceBlockerIndex &walls)
{
    if (!std::isfinite(dt) || dt < 0 || !std::isfinite(wind)) return;
    bool changed = false;
    if (source)
    {
        const auto &landing = source->landing;
        if (!landing.valid() || !(source->elapsed >= 0 && source->elapsed < landing.use.durationSeconds))
        {
            clear();
            return;
        }
        if (!state_ || state_->id != landing.effectIdentity || state_->expired ||
            state_->origin.x != landing.point.x || state_->origin.y != landing.point.y ||
            source->elapsed < state_->elapsed)
        {
            state_ = std::make_unique<State>();
            state_->id = landing.effectIdentity;
            state_->origin = landing.point;
            state_->duration = landing.use.durationSeconds;
            changed = true;
        }
        state_->elapsed = source->elapsed;
    }
    else
    {
        if (!state_ || dt == 0) return;
        if (!state_->expired)
        {
            // A disappeared source before expiry was removed or left the
            // space. Only a naturally exhausted source leaves a cool plume.
            if (state_->elapsed + dt + .0001 < state_->duration)
            {
                clear();
                return;
            }
            state_->expired = true;
            state_->knots.clear();
            changed = true;
        }
        state_->elapsed += dt;
        if (state_->elapsed > state_->duration + 2.6)
        {
            clear();
            return;
        }
    }
    auto &s = *state_;
    const int target = static_cast<int>(s.elapsed * 120. + .0001);
    if (!changed && s.tick == target) return;
    // On re-entry sample the current burn, not hundreds of old smoke
    // steps. A warm-up of up to 400 ms restores the moving core.
    if (target - s.tick > 48)
    {
        s.knots.clear();
        s.smoke.clear();
        s.sparks.clear();
        s.tick = target - 48;
    }
    while (s.tick < target)
        s.advance(wind, walls);
    if (s.expired && s.smoke.empty() && s.sparks.empty())
    {
        clear();
        return;
    }
    s.prepare(wind);
}

void VfxFlare::draw(SDL_Renderer *renderer, const RaidSpaceBlockerIndex &walls, const Visible &visible) const
{
    if (state_) state_->sprite.render(renderer, state_->origin, walls, visible);
}

void VfxFlare::drawFlight(SDL_Renderer *renderer, const ThrownIlluminationFlight &flight,
                          const RaidSpaceBlockerIndex &walls, const Visible &visible)
{
    const auto &l = flight.landing;
    if (!l.valid() || !(flight.elapsed >= 0 && flight.elapsed < l.use.flightSeconds)) return;
    const float u = static_cast<float>(flight.elapsed / l.use.flightSeconds);
    const Vec2 ground{std::lerp(l.origin.x, l.point.x, u), std::lerp(l.origin.y, l.point.y, u)};
    Sprite stick;
    stick.stick(shift(ground, 0, -41 * 4 * u * (1 - u)), .24F - 7.09F * (1 - u), 0);
    if (!renderer || !visible || !visible(ground)) return;
    // One small untextured batch during flight, including the optical pass.
    std::vector<SDL_Vertex> v;
    v.reserve(stick.ink.size() * 6);
    for (const auto &m : stick.ink)
    {
        const Vec2 p = m.point;
        if (!visible(p) || !walls.hasLineOfSight(ground, p)) continue;
        const SDL_FColor color{m.color.r / 255.F, m.color.g / 255.F, m.color.b / 255.F, m.color.a / 255.F};
        for (auto delta : {Vec2{0, 0}, Vec2{1, 0}, Vec2{0, 1}, Vec2{1, 0}, Vec2{1, 1}, Vec2{0, 1}})
            v.push_back({{p.x + delta.x * m.size, p.y + delta.y * m.size}, color, {}});
    }
    if (v.empty()) return;
    SDL_BlendMode old{};
    SDL_GetRenderDrawBlendMode(renderer, &old);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer, nullptr, v.data(), static_cast<int>(v.size()), nullptr, 0);
    SDL_SetRenderDrawBlendMode(renderer, old);
}
