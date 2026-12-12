#include "ui_raid_search.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace ui_raid_search {
namespace {
constexpr Uint32 gold = 0xf5c478, red = 0xf16b56;
constexpr float tau = 2.0F * std::numbers::pi_v<float>;

bool valid(SDL_FRect r) {
    return r.w > 0 && r.h > 0 && std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.x + r.w) && std::isfinite(r.y + r.h);
}

float age(float seconds) {
    return std::isfinite(seconds) ? std::max(0.f, seconds) : 0.f;
}

// Batch the stencil pixels and the small, stepped arcs. Clip the geometry
// against the page here, leaving the caller's SDL clip and viewport in force.
class Pixels {
    SDL_Renderer* renderer;
    SDL_BlendMode blend{};
    SDL_FColor previous{};
    const SDL_FRect* page;
    std::array<SDL_FRect, 256> batch;
    int count{};

    void flush() {
        if (count) SDL_RenderFillRects(renderer, batch.data(), count);
        count = 0;
    }
public:
    explicit Pixels(SDL_Renderer* r, const SDL_FRect* clip = nullptr) : renderer(r), page(clip) {
        SDL_GetRenderDrawColorFloat(r, &previous.r, &previous.g, &previous.b, &previous.a);
        SDL_GetRenderDrawBlendMode(r, &blend);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    }
    ~Pixels() {
        flush();
        SDL_SetRenderDrawBlendMode(renderer, blend);
        SDL_SetRenderDrawColorFloat(renderer, previous.r, previous.g, previous.b, previous.a);
    }
    void color(Uint32 rgb, Uint8 alpha = 255) {
        flush();
        SDL_SetRenderDrawColor(renderer, Uint8(rgb >> 16), Uint8(rgb >> 8), Uint8(rgb), alpha);
    }
    void rect(float x, float y, float w, float h) {
        SDL_FRect b{std::round(x), std::round(y), w, h};
        if (page) {
            const float right = std::min(b.x + b.w, page->x + page->w);
            const float bottom = std::min(b.y + b.h, page->y + page->h);
            b.x = std::max(b.x, page->x);
            b.y = std::max(b.y, page->y);
            b.w = right - b.x;
            b.h = bottom - b.y;
            if (b.w <= 0 || b.h <= 0) return;
        }
        batch[count++] = b;
        if (count == static_cast<int>(batch.size())) flush();
    }
};

void corners(Pixels& p, SDL_FRect b, float length, float thickness, float pad = 0) {
    for (int i : {0, 1}) for (int j : {0, 1}) {
        const float x = b.x + i * b.w - pad, y = b.y + j * b.h - pad;
        p.rect(x - i*length, y - j*thickness, length + 2*pad, thickness + 2*pad);
        p.rect(x - i*thickness, y - j*length, thickness + 2*pad, length + 2*pad);
    }
}

template<std::size_t N>
void glyph(Pixels& p, float x, float y, float step, const char* const (&rows)[N]) {
    for (const auto* row : rows) {
        const auto top = std::round(y);
        for (int i = 0; row[i]; ++i) {
            if (row[i] == '#') {
                const auto left = std::round(x + i*step);
                p.rect(left, top, std::round(x + (i+1)*step) - left, std::round(y+step) - top);
            }
        }
        y += step;
    }
}

void lens(Pixels& p, float x, float y, float seconds, bool still) {
    static constexpr const char* shape[] = {
        "..####....", ".#....#...", "#......#..", "#......#..", "#......#..",
        "#......#..", ".#....##..", "..####.##.", "........##", ".........#"
    };
    const float angle = seconds * 10.4f;
    p.color(0xfaebc9);
    glyph(p, x-10 + (still ? 0 : 3*std::cos(angle)),
             y-10 + (still ? 0 : 2*std::sin(2*angle)), 2, shape);
}

void wire(Pixels& p, SDL_FPoint c, float t, bool failed) {
    const float d = failed ? std::min(t/.14f,1.f) + .17f*std::sin(36*t)*std::max(0.f,1-t/.4f) : 0.f;
    const float a = failed ? .25f*d : .115f*std::sin(14*t);
    const float cs = std::cos(a), sn = std::sin(a);
    c.x += 29 + std::round(9*d);
    c.y += std::round(failed ? d : 2*std::sin(12*t));
    const auto stamp = [&](float x, float y, float width) {
        p.rect(c.x + x*cs - y*sn, c.y + x*sn + y*cs, width, width);
    };
    constexpr SDL_FPoint path[] = {
        {0,-4},{4,0},{23,0},{27,-4},{39,-4},{42,-1},{42,2},{39,5},{28,5},{25,2}
    };
    for (int inset : {0, 1}) {
        p.color(!inset ? 0x101212 : failed ? 0xec7f65 : 0xd9d9c9);
        for (std::size_t i=1; i<std::size(path); ++i) {
            const auto from = path[i-1], to = path[i];
            const float dx = to.x-from.x, dy = to.y-from.y;
            const float n = std::max(std::abs(dx), std::abs(dy));
            for (int j=0; j<=n; ++j)
                stamp(from.x + j*dx/n + inset, from.y + j*dy/n + inset, 4.f - 2.f*inset);
        }
    }
    p.color(0xfffde9);
    for (int i=10; i<=20; ++i) stamp(float(i), 1, 1);
    p.color(failed ? red : 0xd09850);
    for (int i=32; i<=37; ++i) {
        stamp(float(i), -4, 3);
        stamp(float(i), 5, 3);
    }
}

void disk(Pixels& p, SDL_FPoint c, float radius) {
    for (float y = -radius; y <= radius; y+=2) {
        const float w = 2 * std::round(std::sqrt(radius*radius-y*y)/2);
        p.rect(c.x-1-w, c.y-1+y, 2*w+2, 2);
    }
}

void arc(Pixels& p, SDL_FPoint c, float width, float fraction, float start = 0) {
    constexpr int steps = 89;
    for (int i = 0; i <= steps*fraction; ++i) {
        const float a = (float(i)/steps + start) * tau;
        p.rect(c.x-1 + 2*std::round(13*std::sin(a)), c.y-1 - 2*std::round(13*std::cos(a)), width, width);
    }
}
} // namespace

void drawGroundMark(SDL_Renderer* renderer, SDL_FPoint anchor) {
    if (!renderer || !std::isfinite(anchor.x) || !std::isfinite(anchor.y)) return;
    Pixels p(renderer);
    for (int offset : {2, 0}) {
        if (offset) p.color(0x151914, 176);
        else p.color(0xfffefa);
        for (int a=-3; a<=3; ++a)
            p.rect(anchor.x-2 + 4*a, anchor.y-4 + 2*std::abs(a) + offset, 4, 4);
    }
}

void drawUnknown(SDL_Renderer* renderer, SDL_FRect bounds, SDL_FRect clip,
                 bool active, float elapsedSeconds, bool reducedMotion) {
    if (!renderer || !valid(bounds) || !valid(clip) || bounds.w < 12 || bounds.h < 12 ||
        !SDL_HasRectIntersectionFloat(&bounds, &clip)) return;
    Pixels p(renderer, &clip);
    const float x=std::round(bounds.x), y=std::round(bounds.y);
    const float w=std::round(bounds.w), h=std::round(bounds.h);
    p.color(0x292925);
    p.rect(x+2, y+2, w-3, h-3);
    // The diagonal pattern, corners and lens are anchored to the *whole*
    // footprint. A page edge never becomes an item edge.
    p.color(0x3e3d37);
    const float top = std::max(5.f, std::floor(clip.y-y));
    const float left = std::max(5.f, std::floor(clip.x-x));
    const float bottom = std::min(h-4, clip.y+clip.h-y);
    const float right = std::min(w-4, clip.x+clip.w-x);
    for (float r=top; r<bottom; ++r) {
        const float origin = 5 + std::fmod(h-r, 9.f);
        for (float col=origin+9*std::ceil((left-origin)/9); col<right; col+=9)
            p.rect(x+col, y+r, 1, 1);
    }
    p.color(active ? 0xa78959 : 0x585348);
    p.rect(x+3,y+3,w-5,1); p.rect(x+3,y+h-3,w-5,1);
    p.rect(x+3,y+3,1,h-5); p.rect(x+w-3,y+3,1,h-5);
    p.color(active ? 0xe8c089 : 0xa19884);
    corners(p, {x+3,y+3,w-5,h-5}, 6, active ? 2.f : 1.f);
    if (active) lens(p, x+w*.5f, y+h*.5f, age(elapsedSeconds), reducedMotion);
}

void detail::drawCorners(SDL_Renderer* renderer, SDL_FRect bounds, bool failed) {
    if (!renderer || !valid(bounds)) return;
    Pixels p(renderer);
    const SDL_FRect frame{bounds.x-4, bounds.y-4, bounds.w+8, bounds.h+8};
    p.color(0x121211);
    corners(p, frame, 9, 2, 1);
    p.color(failed ? red : gold);
    corners(p, frame, 9, 2);
}

void detail::drawLock(SDL_Renderer* renderer, SDL_FPoint center, Action action, Feedback feedback) {
    if (!renderer || feedback.phase == Phase::Idle || action == Action::Search ||
        !std::isfinite(center.x) || !std::isfinite(center.y)) return;
    static constexpr const char* lock[] = {
        "..###..",".##.##.",".#...#.",".#...#.","#######","###.###","##...##","###.###","#######"
    };
    Pixels p(renderer);
    const bool failed = feedback.phase == Phase::Failed;
    const float t = feedback.reducedMotion ? 0.f : age(feedback.seconds);
    if (failed) center.x += std::round(std::sin(t*77)*5*std::max(0.f,1-t/.18f));
    if (action == Action::Pick) wire(p, center, t, failed);
    p.color(0x131516); disk(p,center,30);
    p.color(0x605c4f); arc(p,center,3,1);
    p.color(0x24231f); disk(p,center,22);
    const float life = std::max(0.f, 1-t/.31f);
    if (failed) {
        p.color(feedback.reducedMotion ? 0xaa5340 : red);
        for (int n=0; n<4; ++n) arc(p,center,4,.105f+.12f*life,n*.25f+.02f);
    } else {
        p.color(gold);
        if (feedback.fraction > 0) arc(p,center,4,std::min(1.f,feedback.fraction));
    }
    p.color(failed ? 0x764235 : 0xf3e4c5);
    glyph(p, center.x+1-7*1.35f, center.y+1-9*1.35f, 2.7f, lock);
    if (!failed) return;
    p.color(red);
    for (int i=-10; i<=8; ++i) {
        p.rect(center.x+i,center.y+i,4,4);
        p.rect(center.x+i,center.y-2-i,4,4);
    }
    if (!feedback.reducedMotion && t<.3f) {
        p.color(0xf9ad71);
        const float radius=31+13*(1-life);
        for (int j=0; j<4; ++j) {
            const float a=j*tau*.25f+.74f;
            p.rect(center.x+std::sin(a)*radius,center.y+std::cos(a)*radius,4,4);
        }
    }
}
} // namespace ui_raid_search
