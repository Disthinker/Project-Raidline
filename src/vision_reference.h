#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

// Unit-independent implementation of the supplied vision.js / render.js math.
// The caller owns ordering, temporal memory and gameplay authorization.
namespace vision {
struct Eye {
    double x{}, y{}, eye{}, fx{}, fy{}, radius{}, cos{};
};
struct Box {
    double x{}, y{}, w{}, d{}, z{}, cap{-1}, pad{-1};
};
using Boxes = std::span<const Box>;

inline double smooth(double a, double b, double x) noexcept {
    const double t = std::clamp((x-a)/(b-a), 0., 1.);
    return t*t*(3-2*t);
}

inline double exitT(Eye p, double x, double y, const Box &o) noexcept {
    double lo = 0, hi = std::numeric_limits<double>::infinity();
    const auto slab = [&](double origin, double delta, double l, double r) {
        if (!delta) return origin >= l && origin <= r;
        const auto a = (l-origin)/delta, b = (r-origin)/delta;
        lo = std::max(lo,std::min(a,b));
        hi = std::min(hi,std::max(a,b));
        return hi >= lo;
    };
    return slab(p.x,x-p.x,o.x,o.x+o.w) && slab(p.y,y-p.y,o.y,o.y+o.d) &&
           lo < 1 && hi > 0 ? hi : -1;
}
inline bool wall(Eye p, double x, double y, Boxes solids, const Box *ignore=nullptr) noexcept {
    for (const auto &o : solids)
        if (&o != ignore && exitT(p,x,y,o) >= 0) return true;
    return false;
}
inline double cover(Eye p, double x, double y, Boxes boxes, const Box *ignore=nullptr) noexcept {
    double height = 0;
    for (const auto &o : boxes) {
        if (&o == ignore) continue;
        const double t = exitT(p,x,y,o);
        if (t < 0) continue;
        if (o.z >= p.eye) return std::numeric_limits<double>::infinity();
        if (t > 1) {
            height = std::max(height,o.z);
            continue;
        }
        const double a = o.x+o.w/2-p.x, b = o.y+o.d/2-p.y;
        const double width = std::abs(a)*o.d/2 + std::abs(b)*o.w/2 +
                             (o.pad < 0 ? o.w/4 : o.pad)*std::hypot(a,b);
        if (std::abs(a*(y-p.y)-b*(x-p.x)) > width) continue;
        const double r = std::hypot(x-p.x,y-p.y);
        const double span = std::min(o.cap < 0 ? o.w : o.cap,t*r*o.z/(p.eye-o.z));
        if (span > 0) height = std::max(height,o.z*std::clamp(1-(1-t)*r/span,0.,1.));
    }
    return height;
}
inline bool blind(Eye p, double x, double y) noexcept {
    const double dx=x-p.x, dy=y-p.y, r2=dx*dx+dy*dy;
    return r2>0 && r2<=p.radius*p.radius && -(dx*p.fx+dy*p.fy)>p.cos*std::sqrt(r2);
}
inline double rearTint(Eye p, double x, double y) noexcept {
    const double dx=x-p.x, dy=y-p.y, r=std::hypot(dx,dy);
    if (r==0 || r>p.radius*1.1) return 0;
    const double back=-(dx*p.fx+dy*p.fy)/r;
    return .18*smooth(.04,.28,r/p.radius)*(1-smooth(.62,1.08,r/p.radius))*smooth(.47,.95,back);
}
inline bool visible(Eye p, double x, double y, double z, Boxes solids, Boxes boxes) noexcept {
    return !blind(p,x,y) && !wall(p,x,y,solids) && z>cover(p,x,y,boxes);
}
inline bool reveal(double dx, double dy, int x, int y, double scale=1,double amount=1) noexcept {
    constexpr int bayer[]{0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
    dx /= 24*scale;
    dy /= 21*scale;
    const double q = dx*dx + dy*dy;
    // At full exposure this is exactly the reference ellipse. Fade by
    // changing the number of retained world cells, never by blurring alpha.
    const double cutoff=amount*(q<.43 ? 16. : std::min(16.,(1-q)*28));
    // A float time step can move an exact Bayer tie a few ulps above
    // its threshold. Keep strict ties closed during the transition.
    const double slack=amount<1 ? 16.*std::numeric_limits<float>::epsilon() : 0.;
    return q<1 && bayer[(y&3)*4+(x&3)] + slack < cutoff;
}
inline constexpr double solidShade = 160./255;
inline double band(double z) noexcept {
    if (z<=0) return 0;
    return std::isinf(z) ? solidShade : .21+.078*std::ceil(5*std::min(1.,z/16));
}
inline double shade(Eye p, double x, double y, Boxes solids, Boxes boxes, const Box *ignore=nullptr) noexcept {
    return wall(p,x,y,solids,ignore) ? solidShade :
           std::max(rearTint(p,x,y),band(cover(p,x,y,boxes,ignore)));
}
inline double soften(double a, double l, double r, double u, double d) noexcept {
    return a>0 && a<.61 ? .72*a+.28*std::min({l,r,u,d}) : a;
}
} // namespace vision

