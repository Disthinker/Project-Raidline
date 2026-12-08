#pragma once
#include "vec2.h"
#include <algorithm>
#include <cmath>

#include <vector>

class RaidSpaceBlockerIndex;

namespace muzzle_smoke {
constexpr float jetDrag = 27.F;
constexpr float airDrag = 2.9F;
constexpr float projection = .74F;
constexpr int tailCapacity = 36;

struct Motion {
    Vec2 ground{}, velocity{};
    float height{}, rise{}, rotation{};
    Vec2 projected() const { return {ground.x, ground.y - projection * height}; }
};

// Shared near-side sweep for smoke in the active space.
void constrain(Motion&, Vec2 previous, Vec2 origin, const RaidSpaceBlockerIndex&,
               std::vector<std::size_t>& scratch);

// Curl of three smooth stream functions. Frequencies are in inverse world
// units. The same world coordinates and clock give every puff the same air.
inline Vec2 air(Vec2 point, float t, float meanWind) {
    const float a = .071F*point.x + .043F*point.y - .77F*t;
    const float b = -.035F*point.x + .068F*point.y + .46F*t;
    const float c = .023F*point.x - .029F*point.y + .31F*t;
    const float gust = 1.F + .16F*std::sin(.91F*t) + .07F*std::sin(1.57F*t);
    return {meanWind*gust + 9.F*std::cos(a) + 12.F*std::cos(b) - 6.F*std::cos(c),
            -14.86F*std::cos(a) + 6.18F*std::cos(b) - 4.76F*std::cos(c)};
}
template<class Particle> void launch(Particle& p) {
    auto& m = p.motion;
    const float forward = p.lingering ? 315.F + 50.F*std::cos(p.phase) : p.forward;
    const float side = p.lingering ? 150.F*std::sin(p.phase) : p.lateral;
    m.ground = p.muzzle;
    m.velocity = {p.direction.x*forward - p.direction.y*side + p.drift.x,
                  p.direction.y*forward + p.direction.x*side + p.drift.y};
    m.rise = p.lingering ? 37.F + .4F*p.lift : p.lift*.65F;
    m.rotation = p.phase;
}

template<class Particle> void advance(Particle& p, float clock, float meanWind, float dt) {
    // age has been advanced already. Integrate only the part after birth.
    const float step = std::min(dt, p.age);
    if (step <= 0) return;
    auto& m = p.motion;
    const float midAge = p.age - .5F*step;
    const float drag = airDrag + (jetDrag-airDrag)*std::exp(-midAge/.082F);
    Vec2 target = air(m.ground, clock - .5F*step, meanWind);
    // The hot puff opens sideways before small neighbouring curls separate.
    const float opening = (p.lingering ? 27.F : 18.F)*std::exp(-midAge/.67F);
    target.x += opening*std::cos(p.phase);
    target.y += opening*std::sin(p.phase);
    const float relax = -std::expm1(-drag*step);
    const auto transport = [&](float& x, float& v, float u) {
        x += u*step + (v-u)*relax/drag;
        v += (u-v)*relax;
    };
    transport(m.ground.x, m.velocity.x, target.x);
    transport(m.ground.y, m.velocity.y, target.y);
    const float liftTarget = 4.F + 19.F*std::exp(-midAge/.8F);
    const float verticalRelax = -std::expm1(-3.2F*step);
    m.height += liftTarget*step + (m.rise-liftTarget)*verticalRelax/3.2F;
    m.rise += (liftTarget-m.rise)*verticalRelax;
    const float curl = std::sin(.046F*m.ground.x - .055F*m.ground.y + .67F*clock);
    m.rotation += step*(.72F*curl + .32F*std::sin(p.phase));
}

struct Sprite {
    float width{}, height{}, angle{}, alpha{}, frameProgress{};
};
inline float ease(float x) { x=std::clamp(x,0.F,1.F); return x*x*(3.F-2.F*x); }
template<class Particle> Sprite appearance(const Particle& p) {
    const float age = std::max(0.F,p.age);
    const float q = std::clamp(age/p.life,0.F,1.F);
    const float stretch = std::exp(-age/.043F);
    const float angle = std::atan2(p.direction.y,p.direction.x)*57.29578F;
    Sprite s;
    if (p.lingering) {
        const float expansion = 1.F + .48F*(-std::expm1(-age*1.45F)) + .26F*q;
        const float shear = (1.F + .17F*q + .09F*std::sin(p.phase + 1.3F*age));
        s.width = p.size*1.28F*expansion*shear;
        s.height = p.size*1.28F*expansion/shear;
        s.angle = p.motion.rotation*57.29578F;
        // Edge erosion is in the advected sprite, independent of screen position.
        s.frameProgress = .14F + .86F*std::pow(q, .83F+.16F*std::sin(p.phase));
        s.alpha = p.density*ease(age/.18F)*(1.F-ease((q-.66F)/.34F))/(expansion*expansion);
    } else {
        const float expansion = .91F + .51F*(-std::expm1(-age*7.F));
        s.width = p.size*expansion*(1.F+.57F*stretch);
        s.height = p.size*expansion*(1.F-.30F*stretch);
        s.angle = angle + p.jitter + p.spin*.11F*(-std::expm1(-3.5F*age))
                  + 26.F*(p.motion.rotation-p.phase);
        s.frameProgress = std::min(1.F, q*(1.13F + .09F*std::cos(p.phase)));
        const float jet = p.highlight ? .65F*ease(age/.010F)*(1.F-ease((age-.018F)/.037F)) : 0.F;
        s.alpha = p.density*(1.F+jet)*ease(age/.012F)*(1.F-ease((q-.28F)/.72F))/(expansion*expansion);
    }
    return s;
}
}

