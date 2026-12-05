#include "player_muzzle_vfx.h"
#include "gameplay_world.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {
constexpr float pi = std::numbers::pi_v<float>;
constexpr std::array<float, 4> lifetimes{.230F, .310F, .390F, .470F};
float smooth(float t) {
    t = std::clamp(t, 0.F, 1.F);
    return t * t * (3 - 2 * t);
}
float distance(Vec2 a, Vec2 b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}
Vec2 limit(Vec2 from, Vec2 to, std::span<const BallisticBlocker> walls) {
    for (const auto &wall : walls) {
        const auto &b = wall.bounds;
        const SDL_FRect rect{b.position.x, b.position.y, b.size.x, b.size.y};
        float x = from.x, y = from.y, endX = to.x, endY = to.y;
        if (SDL_GetRectAndLineIntersectionFloat(&rect, &x, &y, &endX, &endY))
            to = {x, y};
    }
    return to;
}

// Keep a sprite on the source side of nearby walls, including rotated atlas quads.
// All clipping rectangles passed to SDL are relative to the current world viewport.
void stamp(SDL_Renderer *r, SDL_Texture *image, SDL_FRect src, SDL_FRect dst, SDL_FPoint pivot, float angle,
           float alpha, Vec2 origin, std::span<const BallisticBlocker> walls, Vec2 offset = {}) {
    if (!image || alpha <= 0)
        return;
    const Vec2 center{dst.x + pivot.x, dst.y + pivot.y};
    if (distance(limit(origin, center, walls), center) > 0.05F)
        return;
    const float radius = std::hypot(std::max(pivot.x, dst.w - pivot.x), std::max(pivot.y, dst.h - pivot.y));
    float l = center.x - radius, t = center.y - radius, b = center.y + radius, h = center.x + radius;
    bool clip = false;
    for (const auto &wall : walls) {
        const auto &box = wall.bounds;
        const float x = box.position.x, y = box.position.y, right = x + box.size.x, bottom = y + box.size.y;
        if (right <= l || x >= h || bottom <= t || y >= b)
            continue;
        const float dx = std::max(x - origin.x, origin.x - right),
                    dy = std::max(y - origin.y, origin.y - bottom);
        if (dx < 0 && dy < 0)
            return;
        if (dx >= dy) {
            if (origin.x <= x)
                h = std::min(h, x);
            else
                l = std::max(l, right);
        } else if (origin.y <= y)
            b = std::min(b, y);
        else
            t = std::max(t, bottom);
        clip = true;
    }
    SDL_Rect saved{};
    const bool prior = SDL_RenderClipEnabled(r);
    if (clip) {
        SDL_GetRenderClipRect(r, &saved);
        SDL_Rect area{int(std::ceil(l - offset.x)), int(std::ceil(t - offset.y)),
                      int(std::floor(h) - std::ceil(l)), int(std::floor(b) - std::ceil(t))};
        if (area.w <= 0 || area.h <= 0 || (prior && !SDL_GetRectIntersection(&area, &saved, &area)))
            return;
        SDL_SetRenderClipRect(r, &area);
    }
    SDL_SetTextureAlphaModFloat(image, std::clamp(alpha, 0.F, 1.F));
    dst.x -= offset.x;
    dst.y -= offset.y;
    SDL_RenderTextureRotated(r, image, &src, &dst, angle, &pivot, SDL_FLIP_NONE);
    if (clip)
        SDL_SetRenderClipRect(r, prior ? &saved : nullptr);
}
} // namespace

bool PlayerMuzzleVfx::load(SDL_Renderer *renderer, const std::filesystem::path &root) {
    smoke_ = loadInventoryTexture(renderer, root / "smoke.png");
    flash_ = loadInventoryTexture(renderer, root / "flash.png");
    if (!smoke_.valid() || !flash_.valid())
        return false;
    SDL_SetTextureScaleMode(smoke_.get(), SDL_SCALEMODE_NEAREST);
    SDL_SetTextureScaleMode(flash_.get(), SDL_SCALEMODE_NEAREST);
    return smoke_.get()->w == 480 && smoke_.get()->h == 120 && flash_.get()->w == 288 &&
           flash_.get()->h == 640;
}
void PlayerMuzzleVfx::clear() {
    shots_.clear();
    groups_.clear();
    particles_.clear();
    last_.reset();
    previousPosition_.reset();
    inheritedDrift_ = {};
}
void PlayerMuzzleVfx::advance(float dt) {
    if (!(dt > 0))
        return;
    for (auto &s : shots_)
        s.age += dt;
    for (auto &p : particles_)
        p.age += dt;
    for (auto &g : groups_)
        g.age += dt;
    std::erase_if(shots_, [](const Shot &s) { return s.age > 3.5F; });
    std::erase_if(particles_, [](const Particle &p) { return p.age >= p.life; });
    std::erase_if(groups_, [](const Group &g) { return g.age > lifetimes[std::min(g.count, 4U) - 1]; });
}
void PlayerMuzzleVfx::trackMovement(Vec2 position, float dt) {
    if (dt <= 0) return;
    if (previousPosition_) {
        const Vec2 delta{position.x - previousPosition_->x, position.y - previousPosition_->y};
        const float speed = std::hypot(delta.x, delta.y) / dt;
        const float fraction = speed > 0 ? std::min(.10F, 16.F / speed) / dt : 0.F;
        inheritedDrift_ = {delta.x * fraction, delta.y * fraction};
    }
    previousPosition_ = position;
}

WeaponRecoilStroke visualWeaponRecoil(WeaponRecoilFamily family, const WeaponUseDefinition &use)
{
    using F = WeaponRecoilFamily;
    // At neutral attributes. Times are seconds, travel is in logical pixels.
    WeaponRecoilStroke stroke;
    switch (family) {
    case F::Pistol:    stroke = {4.8F, 8.0F, .018F, .101F, .45F}; break;
    case F::Compact:   stroke = {2.1F, 2.1F, .016F, .081F, .22F}; break;
    case F::Rifle:     stroke = {3.2F, 2.8F, .021F, .115F, .27F}; break;
    case F::Support:   stroke = {2.7F, 1.2F, .023F, .114F, .19F}; break;
    case F::Precision: stroke = {4.6F, 3.6F, .025F, .144F, .35F}; break;
    case F::Sniper:    stroke = {7.2F, 5.0F, .029F, .190F, .40F}; break;
    case F::Shotgun:   stroke = {5.9F, 5.2F, .024F, .146F, .38F}; break;
    }
    const float control = std::clamp(use.recoilControl / 100.F, 0.F, 1.F);
    const float stability = std::clamp(use.stability / 100.F, 0.F, 1.F);
    stroke.backPixels *= std::lerp(1.45F, .55F, control);
    stroke.liftDegrees *= std::lerp(1.55F, .45F, control);
    stroke.returnSeconds *= std::lerp(1.65F, .35F, stability);
    stroke.overlap *= 1.F - .8F * stability;
    return stroke;
}

WeaponRecoilOffset PlayerMuzzleVfx::recoilOffset(std::uint64_t weapon) const
{
    // The strongest stroke dominates; overlapping tails fill a bounded fraction
    // of the travel remaining to that weapon's peak. Both limits follow the fit.
    WeaponRecoilOffset peak{}, residual{};
    float limitBack = 0, limitLift = 0;
    for (const auto &shot : shots_) {
        const auto &s = shot.recoil;
        if (shot.weapon != weapon || shot.age >= s.peakSeconds + s.returnSeconds) continue;
        const float pulse = shot.age < s.peakSeconds ? smooth(shot.age / s.peakSeconds)
            : 1.F - smooth((shot.age - s.peakSeconds) / s.returnSeconds);
        const float back = s.backPixels * pulse, lift = s.liftDegrees * pulse;
        residual.backPixels += std::min(peak.backPixels, back) * s.overlap;
        residual.liftDegrees += std::min(peak.liftDegrees, lift) * s.overlap;
        peak.backPixels = std::max(peak.backPixels, back);
        peak.liftDegrees = std::max(peak.liftDegrees, lift);
        limitBack = std::max(limitBack, s.backPixels * (1.F + s.overlap));
        limitLift = std::max(limitLift, s.liftDegrees * (1.F + s.overlap));
    }
    return {std::min(limitBack, peak.backPixels + residual.backPixels),
            std::min(limitLift, peak.liftDegrees + residual.liftDegrees)};
}
const PlayerMuzzleVfx::Shot *PlayerMuzzleVfx::find(ShotId id) const {
    const auto it = std::find_if(shots_.begin(), shots_.end(), [&](const Shot &s) { return s.id == id; });
    return it == shots_.end() ? nullptr : &*it;
}
void PlayerMuzzleVfx::hit(const HitResult &hit) {
    for (auto &s : shots_)
        if (s.id == hit.shotId)
            s.impact = hit.position;
}
void PlayerMuzzleVfx::accept(const ShotFeedbackPresentationSnapshot &event, Vec2 muzzle, Vec2 observer,
                             float scale, std::uint64_t weapon, std::span<const BallisticBlocker> walls, WeaponRecoilStroke recoil) {
    if (!event.shotId || (last_ && event.shotId <= last_->id))
        return;
    const auto dir = event.direction;
    const bool blocked = distance(limit(observer, muzzle, walls), muzzle) > 0.05F;
    // Hash the event rather than cycling atlas rows. Exclude the previous outline.
    std::uint32_t bits = static_cast<std::uint32_t>(event.shotId) * 0x9e3779b9U;
    bits ^= bits >> 16;
    bits *= 0x21f0aaadU;
    bits ^= bits >> 15;
    const unsigned shape = last_ ? (last_->shape + 1U + bits % 3U) % 4U : bits % 4U;
    last_ =
        Shot{event.shotId, muzzle, event.origin, dir, observer, 0, scale, shape, weapon,
             blocked, {}, recoil};
    shots_.push_back(*last_);
    if (blocked)
        return;
    auto group = std::find_if(groups_.rbegin(), groups_.rend(), [&](const Group &g) {
        return g.weapon == weapon && g.age <= .16F && distance(g.at, muzzle) <= 24 &&
               g.direction.x * dir.x + g.direction.y * dir.y >= .70710678F;
    });
    if (group == groups_.rend()) {
        if (groups_.size() == 4) {
            const auto oldest = groups_.front().id;
            std::erase_if(particles_, [&](const Particle &p) { return !p.lingering && p.group == oldest; });
            groups_.erase(groups_.begin());
        }
        groups_.push_back({event.shotId, weapon, muzzle, dir, 0, 0});
        group = groups_.rbegin();
    }
    group->age = 0;
    group->direction = dir;
    const unsigned stage = std::min(++group->count, 4U) - 1;
    const auto belongs = [&](const Particle &p) { return !p.lingering && p.group == group->id; };
    while (std::count_if(particles_.begin(), particles_.end(), belongs) > 19)
        particles_.erase(std::find_if(particles_.begin(), particles_.end(), belongs));
    std::uint32_t seed = 0x75250du + 31337u * static_cast<unsigned>(event.shotId);
    const auto uniform = [&](float low, float high) {
        seed = 1664525u * seed + 1013904223u;
        return std::lerp(low, high, float(seed >> 8) / 16777216.F);
    };
    constexpr std::array<float, 5> delays{0, .008F, .008F, .016F, .024F};
    constexpr std::array<float, 4> mass{1, 1.11F, 1.23F, 1.34F}, density{1, 1.07F, 1.16F, 1.25F};
    for (int i = 0; i < 5; ++i) {
        const bool plume = i < 2;
        Particle p;
        p.group = group->id;
        p.muzzle = muzzle;
        p.direction = dir;
        p.age = -delays[i];
        p.drift = inheritedDrift_;
        p.row = plume ? int(uniform(0, 1.999F)) : 2;
        p.highlight = i == 0;
        constexpr std::array<float, 4> referenceLife{.195F, .260F, .330F, .390F};
        const float fraction = i == 1 ? 1.F : uniform(.66F, .89F);
        p.life = lifetimes[stage] * fraction * uniform(.91F, 1.09F) - delays[i];
        p.motionLife = referenceLife[stage] * fraction - delays[i];
        p.curl = plume ? uniform(4, 8.5F) : uniform(6, 13);
        p.curlRate = (i % 2 ? 1 : -1) * uniform(10, 26);
        p.jitter = uniform(-13, 13);
        p.size = scale * mass[stage] * (plume ? uniform(13, 17) : uniform(7, 11));
        p.forward = i == 0 ? uniform(680, 865) : uniform(365, 730);
        p.lateral = (i % 2 ? 1 : -1) * (plume ? uniform(31, 85) : uniform(96, 186));
        p.lift = uniform(31, 57);
        p.phase = uniform(-pi, pi);
        p.spin = uniform(-240, 240);
        p.density = density[stage] * (plume ? uniform(.40F, .53F) : uniform(.20F, .30F));
        particles_.push_back(p);
    }
    const int wisps = group->count >= 4 ? 2 : 1;
    for (int i = 0; i < wisps; ++i) {
            Particle p;
            p.group = group->id;
            p.muzzle = muzzle;
            p.direction = dir;
            p.age = -uniform(.080F, .115F);
            p.life = group->count >= 4 ? uniform(2.75F, 3.1F) : uniform(.85F, 1.35F);
            p.size = scale * uniform(12, 16);
            p.row = int(uniform(0, 2.999F));
            p.drift = inheritedDrift_;
            p.lingering = true;
            p.lift = uniform(22, 32);
            p.phase = uniform(-pi, pi);
            p.curlRate = uniform(-.76F, .76F);
            p.riseRadius = uniform(15, 23);
            p.fadeRadius = uniform(27, 43);
            p.density = uniform(.14F, .22F) * (.7F + .1F * stage);
            particles_.push_back(p);
        }
    const auto lingering = [](const Particle &p) { return p.lingering; };
    while (particles_.size() > 96 || std::count_if(particles_.begin(), particles_.end(), lingering) > 18) {
        auto it = std::find_if(particles_.begin(), particles_.end(), lingering);
        particles_.erase(it == particles_.end() ? particles_.begin() : it);
    }
}

void PlayerMuzzleVfx::draw(SDL_Renderer *r, std::span<const BallisticBlocker> walls) const {
    for (const auto &s : shots_) {
        const int frame = int(s.age * 60);
        if (s.blocked || frame >= 3 || distance(limit(s.observer, s.muzzle, walls), s.muzzle) > .05F)
            continue;
        const int row = (s.scale == 3 ? 4 : 0) + s.shape;
        stamp(r, flash_.get(), {float(frame * 96), float(row * 80), 96, 80},
              {s.muzzle.x - 24, s.muzzle.y - 40, 96, 80}, {24, 40},
              std::atan2(s.direction.y, s.direction.x) * 180 / pi, 1, s.muzzle, walls);
    }
    if (particles_.empty())
        return;
    // Composite smoke density once before applying the v4.3 opacity ceiling.
    // The local target follows the particles, independently of camera and lens scale.
    float left = particles_.front().muzzle.x, right = left, top = particles_.front().muzzle.y, bottom = top;
    float highlight = 0;
    for (const auto &p : particles_) {
        left = std::min(left, p.muzzle.x);
        right = std::max(right, p.muzzle.x);
        top = std::min(top, p.muzzle.y);
        bottom = std::max(bottom, p.muzzle.y);
        if (p.highlight)
            highlight = std::max(highlight, smooth(p.age / .010F) * (1 - smooth((p.age - .018F) / .037F)));
    }
    const Vec2 offset{std::floor(left) - 160, std::floor(top) - 160};
    const int widthNeeded = int(std::ceil(right) - offset.x) + 160,
              heightNeeded = int(std::ceil(bottom) - offset.y) + 160;
    if (!smokeComposite_.valid() || smokeComposite_.get()->w < widthNeeded ||
        smokeComposite_.get()->h < heightNeeded) {
        const int w = (widthNeeded + 63) / 64 * 64, h = (heightNeeded + 63) / 64 * 64;
        smokeComposite_ =
            Texture{SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h)};
        if (!smokeComposite_.valid())
            return;
        SDL_SetTextureScaleMode(smokeComposite_.get(), SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(smokeComposite_.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    }
    const auto previous = SDL_GetRenderTarget(r);
    SDL_Color color{};
    SDL_GetRenderDrawColor(r, &color.r, &color.g, &color.b, &color.a);
    if (!SDL_SetRenderTarget(r, smokeComposite_.get()))
        return;
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    const float cap = std::lerp(.36F, .47F, highlight);
    for (const auto &p : particles_) {
        const auto age = p.age;
        if (age <= 0 || age >= p.life)
            continue;
        const float progress = age / p.life;
        const auto dir = p.direction;
        Vec2 at = p.muzzle;
        float width{}, height{}, angle{}, alpha{}, textureProgress = progress;
        if (p.lingering) {
            const float rise = -std::expm1(-1.55F * age);
            const float radius = p.riseRadius * rise + p.fadeRadius * progress * progress;
            const float heading = p.phase + p.curlRate * age;
            const float forward = 10 * (1 - std::exp(-16 * age));
            at.x += forward * dir.x + radius * std::cos(heading);
            at.y += forward * dir.y - p.lift * rise + radius * std::sin(heading) * .46F;
            height = p.size * (.74F + .39F * rise + .17F * progress) *
                     (1 - .19F * smooth((progress - .49F) / .51F));
            width = height * 1.12F;
            angle = 19 * std::sin(1.4F * age + p.phase);
            alpha = p.density * smooth(age / .26F) * (1 - smooth((progress - .60F) / .40F));
        } else {
            const float jet = .035F * (1 - std::exp(-age / .035F)), late = std::max(0.F, age - .020F);
            const float curl = p.curl * (1 - std::exp(-8 * late)), phase = p.phase + late * p.curlRate;
            const float along = p.forward * jet + 43 * late + curl * (std::cos(phase) - std::cos(p.phase));
            const float side = p.lateral * (jet + .25F * late) + curl * std::sin(phase);
            at.x += along * dir.x - side * dir.y;
            at.y += along * dir.y + side * dir.x - p.lift * late * (1 - std::exp(-10 * late));
            const float rollEnd = .78F * p.motionLife;
            textureProgress =
                age <= rollEnd ? age / p.motionLife : .78F + .22F * (age - rollEnd) / (p.life - rollEnd);
            const float size = p.size * (.84F + .43F * smooth(age / p.motionLife)),
                        squash = std::exp(-age / .032F);
            width = size * (1 + .53F * squash);
            height = size * (1 - .29F * squash);
            angle = std::atan2(dir.y, dir.x) * 180 / pi + p.jitter + p.spin * (jet + .85F * late);
            const float jetLight =
                p.highlight ? smooth(age / .010F) * (1 - smooth((age - .018F) / .037F)) : 0;
            alpha = p.density * (1 + .60F * jetLight) * smooth(age / (p.highlight ? .010F : .018F)) *
                    (1 - smooth((progress - .23F) / .77F));
        }
        const float carry = -std::expm1(-4.F * age) / 4.F;
        const float breeze = .009F * p.muzzle.x + .006F * p.muzzle.y;
        at.x += p.drift.x * carry + 4.F * (std::sin(breeze + age * .8F) - std::sin(breeze));
        at.y += p.drift.y * carry + 1.3F * (std::cos(breeze) - std::cos(breeze + age));
        const int frame = std::clamp(int(textureProgress * 12), 0, 11);
        stamp(r, smoke_.get(), {float(frame * 40), float(p.row * 40), 40, 40},
              {at.x - width / 2, at.y - height / 2, width, height}, {width / 2, height / 2}, angle,
              1 - std::exp(-alpha / cap), p.muzzle, walls, offset);
    }
    SDL_SetRenderTarget(r, previous);
    SDL_SetRenderDrawColor(r, color.r, color.g, color.b, color.a);
    SDL_SetTextureColorModFloat(smokeComposite_.get(), cap, cap, cap);
    SDL_SetTextureAlphaModFloat(smokeComposite_.get(), cap);
    const SDL_FRect source{0, 0, float(widthNeeded), float(heightNeeded)};
    const SDL_FRect dest{offset.x, offset.y, source.w, source.h};
    SDL_RenderTexture(r, smokeComposite_.get(), &source, &dest);
}

void PlayerMuzzleVfx::tracer(SDL_Renderer *r, const ShotPresentationSnapshot &sample,
                             std::span<const BallisticBlocker> walls) const {
    const auto *s = find(sample.shotId);
    if (!s || s->blocked || sample.tracerStyle == TracerStyle::None ||
        distance(limit(s->observer, s->muzzle, walls), s->muzzle) > .05F)
        return;
    // Keep hits under simulation authority. The visual ray can travel faster, but never
    // past a published contact, an intervening wall or the checked world range.
    const Vec2 aim = s->impact.value_or(Vec2{s->logical.x + s->direction.x * sample.maximumDistance,
                                             s->logical.y + s->direction.y * sample.maximumDistance});
    const Vec2 target = limit(s->muzzle, aim, walls);
    if ((target.x - s->muzzle.x) * s->direction.x + (target.y - s->muzzle.y) * s->direction.y <= 0)
        return;
    const float range = distance(s->muzzle, target);
    if (range <= .01F)
        return;
    const float head = std::min({range, sample.travelled * 1.25F, s->age == 0 ? 30.F : range});
    const float tail = std::max(0.F, head - 30);
    const float count = std::ceil(head - tail);
    if (count <= 0)
        return;
    for (int i = 0; i <= int(count); ++i) {
        const float t = i / count;
        const float along = std::lerp(tail, head, t) / range;
        SDL_SetRenderDrawColor(r, 242, 222, 163,
                               Uint8((20 + 185 * std::pow(t, 1.4F)) * (s->impact ? .75F : 1.F)));
        const Vec2 pixel{std::round(std::lerp(s->muzzle.x, target.x, along)),
                         std::round(std::lerp(s->muzzle.y, target.y, along))};
        SDL_RenderPoint(r, pixel.x, pixel.y);
        if (t >= .67F) {
            const bool horizontal = std::abs(target.x-s->muzzle.x) >= std::abs(target.y-s->muzzle.y);
            const Vec2 edge{pixel.x + (horizontal ? 0.F : 1.F), pixel.y + (horizontal ? 1.F : 0.F)};
            if (distance(limit(s->muzzle, edge, walls), edge) < .05F) {
                SDL_SetRenderDrawColor(r, 242, 222, 163, static_cast<Uint8>(42.F * t));
                SDL_RenderPoint(r, edge.x, edge.y);
            }
        }
    }
}
