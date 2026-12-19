#include "ui_merchant_layout.h"

#include "profile_container_presentation.h"
#include "texture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string_view>
#include <utility>

namespace {
using Ink = std::uint32_t;
constexpr Ink outline = 0x171815, trim = 0xa39d86, linen = 0xe2d5ae, leather = 0x6e624e, dark = 0x40382e;
constexpr Ink steel = 0x8e9793, silver = 0xc8cec0, glint = 0xf6eed0, iron = 0x40494a, brass = 0xd9aa55;

int rounded(double n) {
    return static_cast<int>(std::lround(n));
}
int arc(double x, double radius, int height) {
    const double u = x / radius;
    return rounded(std::sqrt(std::max(0.0, 1.0 - u * u)) * height);
}

// The shop drawings are authored on a 56px grid, with a longer axis for
// rectangular items. Rasterize once on the CPU without changing the target,
// viewport, draw color, clipping or blend mode of the host renderer.
class Stamp {
    static constexpr int side = 96;
    std::array<Ink, side * side> pixels{};
    int dx = 2, dy = 2;

    void rect(int x, int y, int w, int h, Ink ink) {
        const int first = std::clamp(x + dx, 1, side - 1), last = std::clamp(x + dx + w, 1, side - 1);
        for (int row = std::max(1, y + dy); row < std::min(side - 1, y + dy + h); ++row)
            if (last > first)
                std::fill(pixels.begin() + row * side + first, pixels.begin() + row * side + last,
                          ink | 0xff000000u);
    }
    void edge(int x, int y, int w, int h, Ink ink, int n) {
        rect(x, y, w, n, ink);
        rect(x, y + h - n, w, n, ink);
        rect(x, y, n, h, ink);
        rect(x + w - n, y, n, h, ink);
    }
    void oval(int x, int y, int rx, int ry, Ink ink) {
        for (int j = -ry; j < ry; ++j) {
            const int half = arc(j + .5, ry, rx);
            rect(x - half, y + j, half * 2, 1, ink);
        }
    }
    void line(int x, int y, int ex, int ey, Ink ink, int n = 1) {
        const int w = std::abs(ex - x), h = -std::abs(ey - y), sx = x < ex ? 1 : -1, sy = y < ey ? 1 : -1;
        int error = w + h;
        for (;;) {
            rect(x, y, n, n, ink);
            if (x == ex && y == ey)
                break;
            const int e = 2 * error;
            if (e >= h) {
                error += h;
                x += sx;
            }
            if (e <= w) {
                error += w;
                y += sy;
            }
        }
    }
    void polygon(std::initializer_list<int> vertices, Ink ink) {
        std::array<int, 32> cuts{};
        if (vertices.size() < 6 || vertices.size() % 2 || vertices.size() > 2 * cuts.size())
            return;
        const int n = static_cast<int>(vertices.size());
        const auto *xy = vertices.begin();
        int top = side, bottom = 0;
        for (int i = 1; i < n; i += 2) {
            top = std::min(top, xy[i]);
            bottom = std::max(bottom, xy[i]);
        }
        for (int y = top; y < bottom; ++y) {
            int count = 0;
            for (int i = 0, j = n - 2; i < n; j = i, i += 2) {
                const int a = xy[i + 1], b = xy[j + 1];
                if ((a > y) != (b > y))
                    cuts[count++] = rounded(xy[i] + (y + .5 - a) * (xy[j] - xy[i]) / (b - a));
            }
            std::sort(cuts.begin(), cuts.begin() + count);
            for (int i = 1; i < count; i += 2)
                rect(cuts[i - 1], y, cuts[i] - cuts[i - 1], 1, ink);
        }
    }

    // Retain hard pixel edges and remove transparent margins before fitting.
    Texture upload(SDL_Renderer *renderer, int grain) {
        int left = side, top = side, right = -1, bottom = -1;
        std::uint32_t noise = 4135;
        for (int y = 1; y < side - 1; ++y)
            for (int x = 1; x < side - 1; ++x) {
                auto &p = pixels[y * side + x];
                if (!p)
                    continue;
                left = std::min(x, left);
                right = std::max(x, right);
                top = std::min(y, top);
                bottom = std::max(y, bottom);
                noise = noise * 1664525u + 1013904223u;
                const int shade = static_cast<int>(noise >> 24) * grain / 255 - grain / 2;
                auto channel = [&](int shift) {
                    return static_cast<Ink>(std::clamp(static_cast<int>((p >> shift) & 255u) + shade, 0, 255))
                           << shift;
                };
                p = 0xff000000u | channel(16) | channel(8) | channel(0);
            }
        if (right < left)
            return {};
        // Mark the one-pixel stroke with a sentinel. It cannot grow a second
        // border when the following pixel samples its neighbours.
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x) {
                const int offset = y * side + x;
                if (!(pixels[offset] & 0xff000000u))
                    continue;
                for (const auto step : {-1, 1, -side, side})
                    if (!pixels[offset + step])
                        pixels[offset + step] = 1;
            }
        for (auto &p : pixels)
            if (p == 1)
                p = 0xff12120fu;
        const int w = right - left + 3, h = bottom - top + 3;
        Texture result{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h)};
        if (!result.valid() ||
            !SDL_UpdateTexture(result.get(), nullptr, pixels.data() + (top - 1) * side + left - 1,
                               side * sizeof(Ink)) ||
            !SDL_SetTextureScaleMode(result.get(), SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(result.get(), SDL_BLENDMODE_BLEND))
            return {};
        return result;
    }
    void jar(bool drink) {
        const auto t = drink ? std::array{0x233237, 0x435863, 0x75909a, 0xa0b4b5, 0xc9d2c8, 0x46575d}
                             : std::array{0x43200f, 0x84421b, 0xac5921, 0xd98027, 0xe8ac58, 0x713412};
        oval(28, 43, 13, 5, outline);
        rect(15, 16, 26, 27, outline);
        oval(28, 17, 13, 6, outline);
        rect(16, 17, 24, 26, t[0]);
        oval(28, 42, 12, 5, t[0]);
        rect(17, 16, 20, 26, t[1]);
        oval(27, 42, 10, 4, t[1]);
        rect(18, 16, 13, 28, t[2]);
        rect(19, 17, 5, 27, t[3]);
        rect(20, 17, 2, 27, t[4]);
        oval(28, 17, 12, 5, t[2]);
        oval(26, 16, 9, 4, t[3]);
        oval(23, 16, 5, 2, t[4]);
        rect(35, 15, 2, 29, t[1]);
        for (int j : {20, 39}) {
            line(17, j, 23, j + 2, t[1]);
            rect(24, j + 2, 12, 1, t[0]);
            rect(19, j + 1, 4, 1, t[3]);
        }
        for (int i = 0; i < 24; i++) {
            int off = arc(i - 11.5, 12, 4), y = 19 + off;
            rect(16 + i, y, 1, 14,
                 i < 2    ? 0x9c937b
                 : i < 8  ? 0xeee1bb
                 : i < 16 ? 0xcbbd9c
                 : i < 20 ? 0xa0967c
                          : 0x756c5a);
            rect(16 + i, y + 10, 1, 3, drink ? 0x456371 : i < 13 ? 0xa93923 : 0x682d21);
            if (i > 15 && i < 20)
                rect(16 + i, y + 3, 1, 1 + (i % 3), 0x67584a);
        }
        if (drink) {
            polygon({21, 30, 24, 25, 27, 30, 26, 32, 22, 32}, 0x425f6a);
            rect(25, 32, 5, 1, 0x506c79);
        } else {
            rect(23, 24, 3, 8, 0x913524);
            rect(20, 27, 9, 3, 0x913524);
        }
        int y = drink ? 4 : 7, w = drink ? 8 : 12;
        oval(28, y + 6, w, 4, outline);
        rect(28 - w, y, w * 2, 6, outline);
        oval(28, y, w, 4, outline);
        oval(28, y + 5, w - 1, 4, 0x504f45);
        rect(29 - w, y, w * 2 - 2, 6, 0x948972);
        for (int i = 1; i < w * 2 - 2; i++) {
            const int cap = arc(i - w, w, 3);
            rect(28 - w + i, y + cap, 1, 5, i % 2 ? 0x655f53 : i < w ? 0xdfd5b8 : 0xa69e86);
        }
        oval(28, y, w - 1, 3, 0xded5ba);
        oval(28, y, w - 3, 2, 0xb1ab92);
        rect(24, y - 2, 6, 1, 0xebdeb8);
        if (!drink) {
            for (const auto &[u, b] : {std::pair{12, 45}, std::pair{36, 47}}) {
                polygon({u - 3, b, u + 5, b - 4, u + 8, b - 4, u + 10, b - 2, u + 10, b + 1, u + 1, b + 6,
                         u - 2, b + 5},
                        outline);
                line(u - 1, b + 1, u + 6, b - 3, 0xcfc3a3, 3);
                line(u - 1, b + 2, u + 2, b, 0xaf4029, 3);
                rect(u, b + 1, 2, 1, 0xef8061);
                rect(u + 6, b - 2, 2, 1, 0xf1e7c3);
            }
        }
    }

    void bandage() {
        polygon({19, 29, 41, 22, 40, 29, 51, 35, 54, 41, 50, 45, 44, 43, 35, 47, 23, 43, 16, 43, 8, 39},
                outline);
        polygon({22, 35, 39, 27, 50, 35, 53, 40, 50, 43, 44, 41, 35, 45, 23, 41, 16, 41}, trim);
        line(33, 37, 50, 41, 0x756954, 2);
        line(35, 34, 48, 39, linen, 2);
        polygon({5, 21, 25, 10, 35, 10, 43, 16, 46, 23, 45, 29, 41, 35, 23, 46, 12, 45, 7, 41, 3, 34, 3, 26},
                outline);
        polygon({6, 22, 25, 11, 34, 11, 42, 17, 45, 25, 42, 32, 22, 44, 12, 43, 5, 34}, leather);
        polygon({7, 24, 26, 12, 35, 12, 42, 18, 43, 24, 23, 40, 19, 35, 9, 29}, trim);
        polygon({10, 21, 25, 12, 33, 12, 38, 15, 20, 28}, linen);
        line(13, 21, 27, 13, 0xfff4d9, 2);
        for (int i = 0; i < 4; i++) {
            line(14 + i * 4, 19 - i * 2, 23 + i * 4, 23 - i * 2, 0xa89e85);
            line(24 + i * 4, 23 - i * 2, 29 + i * 4, 32 - i * 2, 0x736c5c);
        }
        oval(17, 32, 13, 13, dark);
        oval(17, 32, 12, 12, 0xcabfa3);
        oval(17, 32, 11, 11, 0x8f856c);
        oval(17, 32, 10, 10, 0xeadfc2);
        oval(17, 32, 9, 9, trim);
        oval(17, 32, 8, 8, 0xcabc9e);
        oval(17, 32, 7, 7, 0x948b75);
        oval(17, 32, 6, 6, 0xe6d8b8);
        oval(17, 32, 5, 5, 0x796c56);
        oval(18, 31, 4, 4, dark);
        rect(16, 28, 5, 3, outline);
        line(10, 24, 13, 23, 0xfff5d5);
        line(22, 38, 24, 36, 0xf3e9ca);
    }

    void strap() {
        polygon({5, 22, 34, 10, 43, 10, 51, 22, 51, 31, 20, 46, 11, 46, 5, 40}, outline);
        polygon({6, 31, 44, 18, 50, 23, 50, 30, 19, 44, 11, 44, 6, 39}, 0x383930);
        for (int d = 0; d < 2; d++) {
            int y = 10 + d * 6;
            polygon({6, 13 + y, 33, y, 42, y, 47, y + 5, 47, y + 10, 17, 23 + y, 10, 23 + y, 6, 20 + y},
                    0x252622);
            polygon({6, 13 + y, 33, y + 1, 41, y + 1, 46, y + 6, 43, y + 9, 15, 20 + y, 9, 20 + y, 6, 18 + y},
                    0x54564c);
            line(8, 13 + y, 34, 2 + y, 0x848474);
            line(16, 20 + y, 42, 9 + y, 0x777868);
        }
        polygon({12, 20, 18, 17, 29, 33, 29, 41, 23, 44, 23, 34}, 0x792d21);
        line(13, 20, 23, 33, 0xbf5333, 2);
        line(18, 18, 28, 32, 0xe17643);
        polygon({26, 13, 31, 11, 44, 25, 44, 33, 38, 36, 38, 27}, 0x171916);
        line(28, 13, 38, 26, trim, 2);
        line(32, 12, 42, 24, dark, 2);
        line(39, 28, 43, 26, trim);
        line(11, 31, 39, 18, outline, 5);
        line(12, 31, 40, 18, 0x706b5a, 3);
        line(12, 31, 39, 18, 0xc1b596);
        line(22, 27, 33, 22, 0x2b2825, 3);
        rect(10, 31, 4, 5, leather);
        rect(10, 30, 4, 2, linen);
    }

    void battery() {
        polygon({10, 16, 28, 7, 36, 7, 43, 15, 43, 20, 26, 45, 19, 49, 11, 45, 7, 39, 7, 31}, outline);
        rect(12, 15, 20, 21, 0x54402b);
        for (int j = 0; j < 2; j++) {
            int x = 7 + j * 16, y = 12 - j * 5;
            rect(x, y, 16, 31, outline);
            oval(x + 8, y + 31, 8, 4, outline);
            oval(x + 8, y, 8, 4, outline);
            oval(x + 8, y + 30, 7, 4, leather);
            rect(x + 1, y, 14, 31, 0x35332d);
            oval(x + 8, y + 28, 7, 4, 0x1f2425);
            for (int i = 1; i < 15; i++) {
                int a = arc(i - 8, 8, 3);
                rect(x + i, y + a, 1, 28,
                     i < 3    ? 0x4d5352
                     : i < 6  ? 0x747671
                     : i < 9  ? 0x4a5354
                     : i < 12 ? 0x333839
                              : 0x171e1f);
                rect(x + i, y + a, 1, 10,
                     i < 3    ? 0xaf5727
                     : i < 6  ? 0xf1aa53
                     : i < 10 ? 0xd18033
                     : i < 13 ? 0xa14e22
                              : 0x72361b);
                rect(x + i, y + a + 9, 1, 1, 0xecd09a);
                rect(x + i, y + a + 27, 1, 1, 0x8c7751);
            }
            rect(x + 4, y + 6, 5, 1, 0xf3e5b7);
            rect(x + 6, y + 4, 1, 5, 0xf3e5b7);
            rect(x + 4, y + 15, 3, 9, 0xded5ac);
            rect(x + 8, y + 15, 1, 5, 0xdcc79e);
            rect(x + 8, y + 22, 1, 2, 0xccc199);
            oval(x + 8, y, 7, 3, 0xc8bda3);
            oval(x + 8, y, 6, 2, 0x756c5b);
            oval(x + 8, y - 1, 3, 2, 0x514b42);
            oval(x + 8, y - 2, 3, 1, 0xf1e8c7);
        }
    }

    void pick() {
        polygon({5, 21, 31, 9, 36, 9, 49, 29, 49, 38, 22, 50, 16, 50, 4, 30}, outline);
        polygon({5, 22, 31, 10, 36, 11, 48, 30, 48, 36, 22, 49, 17, 48, 5, 29}, 0x543123);
        polygon({6, 22, 32, 11, 37, 13, 46, 30, 19, 44, 8, 30}, 0x985d34);
        line(9, 24, 31, 14, 0xe7ac63);
        line(16, 39, 20, 44, 0x482916, 2);
        for (int j = 0; j < 3; j++) {
            int x = 18 + j * 7;
            line(x - 3, 34 - j * 3, x + 10, 10 - j * 3, outline, 3);
            line(x - 3, 34 - j * 3, x + 10, 10 - j * 3, 0xaea78c, 2);
            line(x - 2, 33 - j * 3, x + 10, 10 - j * 3, 0xeee0c2);
            line(x + 10, 10 - j * 3, x + 14, 11 - j * 3, 0xaaac9e, 2);
        }
        polygon({9, 30, 35, 18, 47, 31, 45, 37, 21, 47, 17, 46}, 0x482c1e);
        polygon({10, 30, 35, 20, 45, 31, 20, 43}, 0x895836);
        line(14, 34, 37, 23, 0xb57d49, 2);
        line(13, 31, 36, 21, 0xddac6d);
        line(19, 43, 44, 31, 0x52301a);
        rect(26, 30, 7, 7, dark);
        rect(27, 31, 5, 4, 0xca9650);
        rect(28, 31, 2, 1, linen);
    }

    void tallSpool() {
        oval(28, 76, 20, 9, outline);
        rect(8, 72, 40, 5, dark);
        oval(28, 73, 20, 8, leather);
        oval(28, 72, 18, 7, trim);
        for (int i = 0; i < 19; i++) {
            int y = 68 - i * 3;
            oval(28, y, 16, 7, 0x69331f);
            oval(28, y - 1, 16, 6, 0xaf5530);
            oval(27, y - 2, 13, 5, 0xde8946);
            rect(17, y + 3, 5, 1, 0xfec585);
            rect(38, y + 2, 3, 1, 0x8b4326);
        }
        oval(28, 14, 20, 9, outline);
        oval(28, 12, 20, 8, leather);
        oval(28, 10, 20, 7, trim);
        oval(28, 10, 16, 6, linen);
        oval(28, 10, 10, 5, leather);
        oval(28, 11, 8, 4, outline);
        line(30, 49, 45, 64, 0x4e2418, 3);
        line(31, 49, 46, 64, 0xdc864c);
        line(46, 64, 44, 71, 0xe5a66c);
    }

    void pack() {
        edge(22, 3, 15, 10, outline, 3);
        rect(23, 4, 13, 2, trim);
        polygon({8, 16, 15, 8, 34, 6, 43, 9, 49, 17, 52, 42, 46, 48, 22, 52, 9, 50, 4, 46, 4, 24}, outline);
        polygon({10, 16, 16, 9, 33, 7, 42, 10, 47, 15, 49, 42, 45, 47, 18, 51, 9, 48, 5, 43, 6, 22},
                0x414435);
        polygon({12, 15, 36, 9, 42, 12, 42, 43, 16, 48}, 0x766b49);
        for (int x : {5, 40}) {
            rect(x, 24, 10, 21, 0x212421);
            rect(x + 1, 25, 8, 17, 0x504d36);
            rect(x + 1, 26, 6, 12, 0x786844);
            rect(x + 2, 30, 5, 2, 0x332d21);
            rect(x + 3, 33, 2, 5, 0x8a754e);
            rect(x, 23, 9, 4, 0x6e6546);
            rect(x + 1, 24, 7, 1, 0xb5a272);
        }
        polygon({11, 14, 15, 10, 34, 7, 41, 10, 42, 21, 38, 26, 15, 29, 11, 25}, 0x29291e);
        polygon({12, 14, 16, 11, 34, 8, 40, 10, 41, 20, 37, 23, 16, 26, 12, 24}, 0x958356);
        line(13, 14, 34, 10, 0xcbb380, 2);
        line(16, 25, 36, 22, 0xc09c5a);
        for (int x : {16, 33}) {
            int j = x == 16 ? 2 : 0;
            rect(x, 10 + j, 5, 19, 0x3a3222);
            rect(x + 1, 10 + j, 2, 17, 0x5e553d);
            edge(x, 20 + j, 6, 6, leather, 2);
            rect(x, 20 + j, 6, 1, linen);
            rect(x + 1, 22 + j, 4, 2, outline);
        }
        polygon({15, 31, 36, 27, 40, 30, 40, 43, 36, 47, 17, 49, 14, 45}, outline);
        polygon({16, 32, 36, 28, 39, 31, 39, 42, 36, 45, 18, 47, 15, 44}, 0x806f47);
        line(17, 33, 36, 30, 0xb09e67);
        line(16, 36, 38, 33, 0x39352a, 2);
        rect(21, 38, 11, 5, 0x3e3e32);
        rect(23, 39, 7, 1, trim);

        for (int i = 0; i < 7; i++) {
            rect(20 + i * 2, 44 - (i / 3), 1, 1, 0xc19f6b);
            rect(17 + i * 3, 24 - (i / 3), 1, 1, 0xd9ba7a);
        }
        for (int x : {8, 43}) {
            rect(x, 32, 4, 5, dark);
            rect(x, 32, 4, 1, 0xbcaa78);
            rect(x + 1, 33, 2, 3, 0x76684c);
        }
        line(17, 38, 35, 34, dark);
        rect(27, 36, 2, 5, outline);
        rect(27, 36, 1, 3, 0xc3b384);
    }

    void crate() {
        polygon({2, 16, 33, 8, 54, 15, 54, 42, 21, 51, 2, 44}, outline);
        polygon({3, 17, 33, 9, 53, 16, 21, 25}, 0x958052);
        polygon({3, 18, 20, 25, 20, 49, 3, 43}, 0x524435);
        polygon({21, 25, 53, 17, 53, 41, 21, 49}, 0x735b3b);
        for (int j = 0; j < 4; j++) {
            line(4 + j * 4, 16 + j * 2, 32 + j * 5, 9 + j * 2, 0x57402d);
            line(4, 19 + j * 6, 19, 25 + j * 6, 0x231a16);
            line(21, 26 + j * 6, 52, 18 + j * 6, 0x362b21);
            line(21, 27 + j * 6, 52, 19 + j * 6, 0x9d7a49);
        }
        for (int j : {0, 23}) {
            line(4 + j, 16 - rounded(j / 4.0), 20 + j, 23 - rounded(j / 4.0), 0x47493e, 4);
            line(4 + j, 16 - rounded(j / 4.0), 20 + j, 23 - rounded(j / 4.0), 0x9b967a);
            rect(21 + j, 24 - rounded(j / 4.0), 4, 24, 0x373a31);
            rect(22 + j, 24 - rounded(j / 4.0), 1, 23, 0x838170);
            rect(21 + j, 29 - rounded(j / 4.0), 5, 5, dark);
            rect(22 + j, 30 - rounded(j / 4.0), 3, 2, linen);
        }
        polygon({29, 32, 41, 29, 41, 36, 29, 39}, 0xc3ac79);
        rect(31, 33, 3, 4, leather);
        rect(35, 32, 3, 4, leather);

        for (const auto &[x, y] : {std::pair{25, 29}, std::pair{50, 22}, std::pair{25, 45}, std::pair{50, 38},
                                   std::pair{7, 34}, std::pair{16, 36}}) {
            rect(x, y, 2, 2, 0x2c271e);
            rect(x, y, 1, 1, 0xb8a578);
        }
        line(32, 36, 39, 35, 0x8a714a);
        rect(33, 33, 1, 2, 0x78603e);
        rect(38, 32, 2, 2, 0x705b40);
    }

    void fieldPack() {
        edge(22, 2, 13, 12, outline, 3);
        rect(23, 3, 10, 1, trim);
        polygon({8, 13, 43, 9, 45, 31, 13, 37, 8, 28}, outline);
        polygon({9, 14, 41, 11, 43, 31, 14, 35, 9, 27}, 0x244c47);
        line(10, 21, 40, 15, 0x417167, 2);
        for (int i = 0; i < 3; i++) {
            line(8, 10 + i, 42, 5 + i, outline, 8);
            line(8, 11 + i, 42, 6 + i, 0x465d4e, 6);
            line(8, 11 + i, 42, 6 + i, 0x788365, 3);
        }
        oval(47, 10, 6, 6, outline);
        oval(47, 10, 5, 5, 0x818866);
        oval(47, 10, 4, 4, 0x404d3b);
        oval(47, 10, 2, 2, 0x222921);
        for (int x : {14, 35}) {
            rect(x, 10 - rounded(x / 7.0), 4, 12, outline);
            rect(x + 1, 10 - rounded(x / 7.0), 1, 11, leather);
        }
        dy += 12;

        constexpr Ink deep = 0x162a2a, shade = 0x224543, mid = 0x38615c, high = 0x63938a;
        edge(22, 3, 14, 9, outline, 3);
        rect(24, 4, 10, 1, 0xac986a);
        polygon({8, 18, 17, 9, 35, 6, 46, 12, 49, 38, 46, 47, 22, 53, 10, 49, 7, 43}, outline);
        polygon({9, 19, 15, 12, 33, 7, 45, 12, 47, 40, 45, 46, 21, 52, 11, 48}, shade);
        polygon({13, 14, 34, 9, 40, 12, 41, 45, 15, 50}, mid);
        polygon({10, 23, 39, 17, 42, 25, 11, 31}, deep);
        for (const auto &[x, y] : {std::pair{4, 28}, std::pair{40, 23}}) {
            rect(x, y, 11, 18, outline);
            rect(x + 1, y + 1, 9, 15, shade);
            rect(x + 2, y + 2, 5, 12, mid);
            rect(x, y + 1, 10, 6, deep);
            rect(x + 1, y + 1, 8, 4, mid);
            rect(x + 1, y + 1, 6, 1, high);
            rect(x + 2, y + 9, 7, 2, deep);
            rect(x + 4, y + 9, 3, 1, trim);
        }
        polygon({12, 15, 33, 11, 41, 13, 39, 23, 34, 26, 14, 29, 11, 24}, deep);
        polygon({12, 15, 34, 11, 40, 14, 37, 22, 15, 26, 12, 23}, 0x507f77);
        line(14, 24, 36, 20, high);
        polygon({14, 32, 36, 27, 40, 31, 39, 43, 36, 48, 17, 51, 13, 46}, outline);
        polygon({15, 33, 36, 28, 39, 32, 38, 44, 17, 49, 14, 45}, mid);
        line(16, 34, 35, 30, high);
        line(15, 38, 37, 33, deep, 2);
        rect(28, 35, 2, 5, brass);
        line(16, 44, 36, 40, shade, 3);
        line(13, 15, 38, 10, outline, 8);
        line(14, 14, 38, 9, 0x985836, 8);
        line(14, 14, 38, 9, 0xdb9055, 4);
        line(14, 14, 38, 9, 0xeebb73);
        oval(40, 13, 6, 6, outline);
        oval(40, 13, 5, 5, 0xbf7744);
        oval(40, 13, 4, 4, 0x60361d);
        oval(40, 13, 3, 3, 0xd89353);
        rect(39, 12, 3, 3, 0x63361c);
        for (const auto &[x, y] : {std::pair{17, 12}, std::pair{31, 9}}) {
            rect(x, y, 5, 20, deep);
            rect(x + 1, y, 2, 18, 0x917950);
            rect(x + 1, y, 2, 9, 0xc1a26a);
            edge(x - 1, y + 10, 7, 6, outline, 2);
            rect(x, y + 10, 5, 1, linen);
            rect(x, y + 14, 5, 1, trim);
            rect(x, y + 27, 4, 8, deep);
            rect(x + 1, y + 27, 1, 7, leather);
        }
        line(23, 22, 29, 21, 0xd8c6a2, 2);
        rect(21, 15, 2, 1, glint);
    }

    void gear(bool hat, bool pale) {
        const Ink a = pale ? 0xa18e69 : 0x696f50, b = pale ? 0x695e4c : 0x424c37;
        if (hat) {
            if (pale) {
                for (const auto &[x, y] : {std::pair{2, 26}, std::pair{54, 22}}) {
                    rect(x, y, 23, 13, outline);
                    rect(x + 1, y + 1, 20, 11, 0x595743);
                    rect(x + 2, y + 1, 19, 2, 0xb4a178);
                    rect(x + 3, y + 7, 16, 2, 0x28291e);
                }
                edge(68, 19, 11, 17, outline, 3);
                edge(69, 20, 9, 15, trim, 1);
                rect(69, 25, 4, 4, outline);
                dx += 12;
            }
            oval(28, 30, 23, 20, outline);
            oval(28, 27, 22, 19, outline);
            oval(27, 28, 21, 18, b);
            oval(24, 24, 17, 14, a);
            oval(21, 18, 10, 6, 0xb4ad88);
            polygon({4, 29, 33, 32, 46, 25, 52, 32, 51, 39, 40, 44, 27, 37, 12, 39, 5, 38}, outline);
            line(6, 29, 31, 31, 0x45432d, 3);
            line(33, 31, 48, 26, dark, 3);
            line(6, 32, 30, 34, a, 3);
            line(29, 34, 45, 28, b, 4);
            line(22, 37, 28, 46, 0x524632, 2);
            line(29, 46, 43, 40, leather, 2);
            rect(35, 23, 7, 8, dark);
            rect(36, 24, 4, 4, trim);
            rect(17, 24, 3, 2, outline);
        } else {
            polygon(
                {7, 16, 12, 7, 19, 5, 23, 15, 32, 15, 36, 5, 44, 8, 49, 19, 45, 44, 33, 50, 13, 48, 6, 41},
                outline);
            polygon(
                {9, 17, 13, 8, 18, 7, 21, 17, 34, 17, 37, 7, 42, 9, 47, 19, 44, 43, 32, 48, 14, 46, 8, 40},
                b);
            rect(14, 19, 27, 25, a);
            for (int i = 0; i < 4; i++) {
                rect(12, 22 + i * 5, 32, 3, b);
                rect(14, 22 + i * 5, 27, 1, 0x292920);
            }
            for (int i = 0; i < 3; i++) {
                int x = 11 + i * 12;
                rect(x, 27, 11, 17, outline);
                rect(x + 1, 28, 9, 14, a);
                rect(x + 2, 31, 8, 3, b);
                rect(x + 2, 28, 7, 1, trim);
                rect(x + 4, 36, 2, 2, dark);
            }
        }
        if (!hat && pale) {
            for (int x : {13, 25, 37}) {
                rect(x, 35, 6, 1, 0x665639);
                rect(x, 36, 5, 1, 0xb09b73);
                rect(x + 2, 33, 3, 6, 0x574c34);
                rect(x + 2, 35, 3, 2, 0xab976b);
                rect(x, 40, 4, 1, 0x716042);
            }
            for (int x : {11, 37}) {
                rect(x, 12, 6, 5, dark);
                rect(x, 12, 6, 1, trim);
                rect(x + 1, 15, 4, 1, trim);
            }
        }
    }

    void kit() {
        polygon({3, 18, 36, 10, 52, 16, 53, 37, 50, 41, 17, 49, 3, 42}, outline);
        polygon({4, 18, 36, 11, 51, 16, 17, 25}, silver);
        polygon({4, 19, 17, 25, 17, 47, 4, 41}, iron);
        polygon({18, 26, 52, 17, 52, 38, 18, 47}, steel);
        line(5, 18, 36, 11, glint);
        line(17, 25, 50, 16, 0xf2f2df, 2);
        for (int i = 0; i < 3; i++) {
            line(7, 28 + i * 4, 14, 31 + i * 4, 0x232928, 2);
            line(7, 29 + i * 4, 14, 32 + i * 4, steel);
            line(21, 36 + i * 3, 48, 29 + i * 3, 0x5d6666, 2);
            line(21, 37 + i * 3, 48, 30 + i * 3, silver);
        }
        for (int x : {4, 14, 47}) {
            int y = x == 4 ? 19 : x == 14 ? 24 : 17;
            rect(x, y, 4, 22, 0x383f40);
            rect(x + 1, y, 2, 19, steel);
            rect(x, y, 4, 4, iron);
            rect(x, y + 18, 4, 4, iron);
            rect(x + 1, y + 1, 2, 1, silver);
            rect(x + 1, y + 19, 2, 1, silver);
        }
        line(4, 26, 17, 32, outline, 2);
        line(17, 32, 50, 24, outline, 2);
        line(18, 34, 50, 26, silver);
        line(4, 27, 15, 32, trim);
        for (const auto &[x, y] : {std::pair{21, 27}, std::pair{40, 22}}) {
            rect(x, y, 6, 10, outline);
            rect(x + 1, y + 1, 4, 8, iron);
            rect(x + 1, y + 1, 4, 3, silver);
            rect(x + 1, y + 5, 4, 2, 0xc58b41);
            rect(x + 1, y + 5, 3, 1, glint);
            rect(x + 2, y + 8, 2, 1, trim);
        }
        line(14, 18, 35, 13, steel);
        line(18, 21, 39, 16, steel);
        line(19, 16, 19, 11, iron, 4);
        line(32, 13, 32, 8, iron, 4);
        line(19, 10, 32, 7, outline, 4);
        line(20, 10, 32, 7, steel);
        rect(20, 14, 2, 3, glint);
        rect(33, 11, 2, 3, glint);
        polygon({29, 34, 38, 32, 38, 37, 29, 39}, iron);
        line(30, 35, 36, 34, brass);
    }

    void tin() {
        polygon({6, 16, 12, 12, 35, 9, 47, 12, 50, 16, 50, 39, 46, 43, 21, 47, 10, 45, 6, 41}, outline);
        polygon({7, 17, 49, 15, 49, 39, 45, 42, 21, 46, 11, 44, 7, 40}, leather);
        polygon({8, 19, 19, 23, 46, 19, 48, 17, 48, 38, 45, 41, 21, 45, 11, 43, 8, 40}, silver);
        polygon({8, 18, 20, 23, 48, 18, 48, 38, 43, 40, 19, 43, 8, 40}, 0x832e23);
        polygon({16, 22, 43, 18, 43, 39, 19, 43, 14, 40}, 0xb94a2e);
        polygon({9, 22, 18, 25, 45, 21, 48, 19, 48, 23, 44, 25, 18, 29, 9, 26}, 0xdfac52);
        line(17, 26, 41, 22, 0xfaeabe, 2);
        line(18, 41, 42, 38, 0xf4ba5e, 2);
        line(10, 39, 17, 41, 0xba884a);
        oval(30, 33, 11, 6, 0x67291d);
        oval(30, 32, 11, 5, 0xeee0bb);
        polygon({21, 32, 29, 27, 36, 27, 39, 30, 39, 33, 29, 36, 21, 34}, 0x934632);
        polygon({21, 31, 29, 27, 35, 27, 38, 29, 29, 33}, 0xed9870);
        line(24, 31, 29, 29, 0xffc692);
        rect(32, 29, 2, 1, 0xfbd2a1);
        rect(10, 28, 2, 10, 0xca6042);
        rect(12, 30, 1, 5, 0xeca167);
        polygon({7, 16, 13, 13, 34, 10, 46, 13, 49, 16, 43, 20, 20, 23, 9, 20}, iron);
        polygon({7, 16, 13, 13, 34, 10, 46, 13, 48, 15, 42, 18, 20, 22, 9, 19}, silver);
        polygon({10, 16, 34, 11, 45, 14, 42, 17, 20, 20, 12, 18}, 0x817761);
        polygon({11, 16, 34, 12, 44, 14, 41, 16, 21, 19}, 0xbea97e);
        line(9, 16, 29, 12, glint);
        line(19, 21, 39, 18, glint);
        oval(34, 14, 6, 3, iron);
        oval(34, 14, 5, 2, silver);
        oval(36, 14, 2, 1, leather);
        rect(27, 15, 6, 2, silver);
        rect(28, 15, 2, 1, glint);
    }

    void circuit() {
        polygon({3, 14, 41, 6, 53, 12, 53, 39, 15, 50, 3, 43}, outline);
        polygon({4, 15, 40, 7, 52, 12, 52, 38, 15, 49, 4, 42}, 0x123a2e);
        polygon({4, 14, 40, 7, 52, 12, 52, 35, 15, 45, 4, 40}, 0x327358);
        line(4, 14, 40, 7, 0x91b182);
        line(15, 45, 51, 35, 0x5f9774);
        line(4, 39, 15, 45, 0x77a466);
        for (int i = 0; i < 10; i++) {
            int x = 17 + i * 3 + (i > 6 ? 3 : 0), y = 43 - rounded((x - 17) * .27);
            rect(x, y - 2, 2, 6, 0xd89c41);
            rect(x, y - 2, 1, 5, 0xf5d482);
        }
        for (int i = 0; i < 4; i++) {
            int y = 16 + i * 3;
            line(8, y, 23, y - 3, 0x88aa63);
            line(8, 24 + i * 3, 15, 28 + i * 3, 0x9ca95a);
            line(15, 28 + i * 3, 29, 25 + i * 3, 0x79ab68);
            line(33, y + 7, 41, y + 5, 0x9fac61);
            line(41, y + 5, 46, y + 8, 0xa6b376);
        }
        for (const auto &[x, y] :
             {std::pair{8, 17}, std::pair{10, 38}, std::pair{38, 11}, std::pair{47, 33}}) {
            oval(x, y, 3, 2, 0xd0b76d);
            rect(x - 1, y - 1, 2, 2, outline);
        }
        for (int i = 0; i < 5; i++) {
            rect(19 + 3 * i, 18 - i, 1, 4, silver);
            rect(19 + 3 * i, 33 - i, 1, 4, silver);
            line(15, 22 + i * 3, 18, 21 + i * 3, silver);
            line(33, 18 + i * 3, 36, 17 + i * 3, silver);
        }
        polygon({18, 20, 33, 16, 34, 31, 18, 35}, outline);
        polygon({19, 20, 32, 17, 32, 29, 19, 33}, 0x333534);
        line(20, 20, 31, 17, 0x77796d);
        rect(21, 22, 2, 2, trim);
        line(22, 27, 29, 25, 0x8a8774);
        line(22, 29, 27, 28, 0x686c62);
        for (const auto &[x, y] : {std::pair{41, 16}, std::pair{47, 20}, std::pair{12, 26}}) {
            rect(x - 3, y, 6, 6, outline);
            oval(x, y + 5, 3, 2, outline);
            rect(x - 2, y, 2, 5, 0x54687c);
            oval(x, y, 3, 2, silver);
            rect(x - 2, y - 1, 3, 1, glint);
        }
        for (const auto &[x, y] :
             {std::pair{14, 14}, std::pair{30, 35}, std::pair{39, 28}, std::pair{11, 32}}) {
            rect(x, y, 6, 3, outline);
            rect(x, y, 1, 3, silver);
            rect(x + 5, y, 1, 3, silver);
            rect(x + 1, y, 4, 2, 0xbc7e44);
        }
    }

    void pouch(bool food) {
        const Ink top = food ? 0xbfaa5a : 0xce6041, base = food ? 0x756840 : 0xa23c2b;
        if (!food) {

            for (const auto &[x, y] : {std::pair{2, 22}, std::pair{58, 13}}) {
                rect(x, y, 21, 22, outline);
                rect(x + 1, y + 1, 18, 19, 0x782d20);
                rect(x + 2, y + 1, 15, 14, 0xac4a34);
                rect(x + 2, y + 2, 17, 6, 0xcb6147);
                rect(x + 2, y + 9, 15, 2, 0x58281e);
                rect(x + 7, y + 4, 5, 12, dark);
                rect(x + 8, y + 8, 4, 3, trim);
            }
            dx += 13;
        }

        polygon({4, 17, 35, 10, 49, 14, 52, 19, 52, 40, 21, 47, 6, 43, 3, 39}, outline);
        polygon({5, 17, 35, 11, 49, 15, 50, 19, 18, 26}, top);
        polygon({5, 19, 17, 26, 18, 45, 5, 41}, 0x45382b);
        polygon({18, 26, 51, 19, 51, 39, 19, 46}, base);
        line(6, 21, 17, 27, dark, 2);
        line(19, 27, 50, 20, dark, 2);
        line(7, 19, 17, 24, 0xbea278);
        line(18, 24, 49, 17, 0xdac5a1);
        line(19, 44, 49, 37, 0x211e1c, 2);
        if (food) {
            polygon({22, 27, 46, 22, 46, 36, 22, 41}, 0xb5a16b);
            line(25, 31, 40, 28, 0x66564a, 2);
            line(25, 35, 42, 32, 0x6c6040);
            for (int x = 7; x < 49; x += 8)
                rect(x, 16, 1, 3, 0x6a513a);
        } else {
            rect(32, 27, 5, 13, 0xf5e2b5);
            rect(28, 32, 13, 4, 0xf5e2b5);
            line(17, 26, 17, 43, 0x5c2a21, 2);
        }
    }
    void utilityCase(bool upright) {
        const int w = upright ? 34 : 72, h = upright ? 72 : 34;
        const Ink body = upright ? 0x465a55 : 0x776044;
        const Ink lid = upright ? 0x677c72 : 0x9d855e;
        edge(w / 2 - 6, 1, 16, 11, outline, 4);
        rect(w / 2 - 5, 2, 13, 1, trim);
        polygon({2, 10, w - 4, 4, w, 10, w, h - 4, 7, h, 2, h - 6}, outline);
        polygon({4, 11, w - 5, 6, w - 2, 10, 9, 15}, lid);
        polygon({4, 13, 8, 16, 8, h - 3, 4, h - 7}, dark);
        polygon({10, 17, w - 2, 12, w - 2, h - 6, 10, h - 2}, body);
        line(10, 17, w - 3, 12, trim);
        line(10, 20, w - 3, 15, outline, 2);
        for (int x : {11, w - 9}) {
            const int y = x == 11 ? 18 : 14;
            rect(x, y, 6, 9, outline);
            rect(x + 1, y + 1, 4, 6, steel);
            rect(x + 1, y + 3, 4, 2, iron);
        }
        if (upright) {
            for (int y = 30; y <= 60; y += 5) {
                line(13, y, 28, y - 3, dark, 2);
                line(13, y + 2, 28, y - 1, lid);
            }
        } else {
            rect(28, 22, 22, 4, dark);
            rect(30, 22, 16, 2, trim);
        }
    }

    // A sealed parcel is a neutral fallback for inventory groups without an
    // individual drawing. Fit the parcel itself, not its label, to the footprint.
    void parcel(UiMerchantGroup group, int w, int h, unsigned variant) {
        const Ink body = group == UiMerchantGroup::Ammo    ? 0x65563b
                         : group == UiMerchantGroup::Parts ? 0x414947
                                                           : 0x515b44;
        const Ink lid = group == UiMerchantGroup::Ammo    ? 0x9a835b
                        : group == UiMerchantGroup::Parts ? 0x77847d
                                                          : 0x727b57;
        const Ink stripes[]{0xba6749, 0xd1a453, 0x8eac77, 0x7399b7, 0xc4c0a4};
        const Ink stripe = stripes[variant % 5];
        const int width = std::clamp(rounded(60.0 * w / std::max(w, h)), 17, 60);
        const int height = std::clamp(rounded(60.0 * h / std::max(w, h)), 18, 60);
        polygon({1, 6, width - 9, 1, width, 5, width, height - 5, 10, height, 1, height - 5}, outline);
        polygon({3, 6, width - 9, 3, width - 2, 6, 10, 11}, lid);
        polygon({2, 8, 9, 12, 9, height - 2, 2, height - 6}, 0x32342a);
        polygon({11, 12, width - 1, 7, width - 1, height - 6, 11, height - 2}, body);
        line(11, 12, width - 2, 7, trim);
        const int strap = (width - 14) / ((variant & 4u) ? 3 : 5) + 10;
        line(3, 6, strap, 10, outline, 3);
        rect(strap, 10, 4, height - 13, outline);
        line(4, 5, strap, 10, stripe, 2);
        rect(strap, 11, 3, height - 15, stripe);
        if (height >= 29) {
            const int seam = (variant & 2u) ? height - 10 : 14;
            line(11, seam, width - 3, seam - 3, dark, 3);
            line(11, seam, width - 3, seam - 3, stripe, 2);
            if (variant & 8u)
                line(11, seam + 4, width - 3, seam + 1, stripe, 2);
        }
        const int labelX = strap + 6, labelY = height / 2 - 2;
        if (width - labelX > 6 && height >= 23) {
            rect(labelX, labelY, width - labelX - 4, 8, linen);
            rect(labelX + 1, labelY + 2, width - labelX - 6, 2, leather);
            rect(labelX + 1, labelY + 5, (width - labelX) / 2, 1, dark);
        }
        for (int i = 0; i < 3; i++)
            rect(4, 10 + 3 * i, 3, 1, iron);
    }

  public:
    Texture make(SDL_Renderer *renderer, const UiMerchantItem &item) {
        const auto id = item.definition.value();
        const bool sideways =
            item.orientation == ItemOrientation::Degrees90 || item.orientation == ItemOrientation::Degrees270;
        const int width = std::max(1, sideways ? item.h : item.w);
        const int height = std::max(1, sideways ? item.w : item.h);
        if (id == "item.container.backpack_small")
            pack();
        else if (id.starts_with("item.container.backpack_"))
            fieldPack();
        else if (id.starts_with("item.container.chest_rig_"))
            gear(false, true);
        else if (id == "item.container.base_storage_crate")
            crate();
        else if (id.starts_with("item.protective_gear.helmet_"))
            gear(true, id.ends_with("_scout"));
        else if (id.starts_with("item.protective_gear.body_armor_")) {
            if (width < height) {
                rect(9, 39, 38, 28, outline);
                rect(11, 40, 34, 25, 0x424c37);
                for (int i = 48; i < 65; i += 5) {
                    rect(12, i, 32, 3, 0x696f50);
                    rect(14, i, 27, 1, 0x292920);
                }
            }
            gear(false, false);
        } else if (id == "item.medical.bandage_basic" || id == "item.medical.bandage_roll_basic" ||
                   id == "item.loot.toilet_paper")
            bandage();
        else if (id == "item.medical.tourniquet_basic")
            strap();
        else if (id == "item.medical.painkiller_basic")
            jar(false);
        else if (id == "item.loot.sealed_water")
            jar(true);
        else if (id == "item.loot.first_aid_stock")
            pouch(false);
        else if (item.group == UiMerchantGroup::Medical) {
            kit();
            rect(29, 25, 5, 14, 0x9e4035);
            rect(25, 30, 13, 4, 0x9e4035);
        } else if (id == "item.loot.canned_meal")
            tin();
        else if (id == "item.loot.compact_game_set")
            pouch(true);
        else if (id == "item.loot.copper_wire_spool")
            tallSpool();
        else if (id == "item.loot.lockpick")
            pick();
        else if (id.starts_with("item.maintenance."))
            utilityCase(height > width);
        else if (id == "item.loot.machine_tool_set")
            kit();
        else if (id == "item.loot.electronics")
            circuit();
        else if (id == "item.battery.universal")
            battery();
        else {
            unsigned variant = 0;
            for (const char ch : id)
                variant = variant * 31u + static_cast<unsigned char>(ch);
            parcel(item.group, width, height, variant);
        }
        return upload(renderer, width >= 3 ? 13 : 23);
    }
};
} // namespace

struct UiMerchantIcons::State {
    SDL_Renderer *renderer{};
    std::map<ItemDefinitionId, Texture> sprites;
};

UiMerchantIcons::UiMerchantIcons() = default;
UiMerchantIcons::~UiMerchantIcons() = default;
bool UiMerchantIcons::init(SDL_Renderer *renderer) {
    reset();
    if (!renderer)
        return false;
    state_ = std::make_unique<State>();
    state_->renderer = renderer;
    return true;
}
void UiMerchantIcons::reset() {
    state_.reset();
}

void UiMerchantIcons::item(const UiMerchantItem &entry, SDL_FRect bounds) {
    if (!state_ || bounds.w <= 6 || bounds.h <= 6)
        return;
    auto [it, inserted] = state_->sprites.try_emplace(entry.definition);
    if (inserted)
        it->second = Stamp{}.make(state_->renderer, entry);
    auto *sprite = it->second.get();
    if (!sprite)
        return;
    const float padding = std::max(3.0f, std::round(std::min(bounds.w, bounds.h) * .049f));
    const auto fit =
        fitInventoryTexture(static_cast<float>(sprite->w), static_cast<float>(sprite->h),
                            {bounds.x, bounds.y, bounds.w, bounds.h}, entry.orientation, padding);
    const SDL_FRect target{std::floor(fit.x), std::floor(fit.y), std::round(fit.width),
                           std::round(fit.height)};
    const double angle = 90.0 * static_cast<int>(entry.orientation);
    auto shadow = target;
    shadow.x += 1;
    shadow.y += 2;
    SDL_SetTextureColorMod(sprite, 8, 9, 7);
    SDL_SetTextureAlphaMod(sprite, 153);
    SDL_RenderTextureRotated(state_->renderer, sprite, nullptr, &shadow, angle, nullptr, SDL_FLIP_NONE);
    SDL_SetTextureColorMod(sprite, 255, 255, 255);
    SDL_SetTextureAlphaMod(sprite, 255);
    SDL_RenderTextureRotated(state_->renderer, sprite, nullptr, &target, angle, nullptr, SDL_FLIP_NONE);
}
