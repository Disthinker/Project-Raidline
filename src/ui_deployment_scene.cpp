#include "ui_deployment_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {
using Ink = std::uint32_t; // SDL_PIXELFORMAT_ARGB8888
using Mode = UiDeploymentScene::Mode;
constexpr int width = 320, height = 180;
constexpr SDL_FRect screen{0, 0, 1280, 720};
constexpr Ink alpha(Ink c, int opacity) {
    return (c & 0x00ffffffu) | (static_cast<Ink>(opacity) << 24);
}
int rounded(double n) {
    return static_cast<int>(std::floor(n + 0.5));
}

Ink mix(Ink background, Ink foreground, int weight) {
    const auto channel = [&](int shift) {
        const auto a = static_cast<int>(background >> shift & 255);
        const auto b = static_cast<int>(foreground >> shift & 255);
        return static_cast<Ink>((a * (255 - weight) + b * weight + 127) / 255) << shift;
    };
    return 0xff000000u | channel(16) | channel(8) | channel(0);
}

Ink over(Ink background, Ink foreground) {
    const int a = static_cast<int>(foreground >> 24);
    if (!a)
        return background;
    if (a == 255 || (background >> 24) == 0)
        return foreground;
    const int opacity = a + ((255 - a) * static_cast<int>(background >> 24) + 127) / 255;
    return alpha(mix(background, foreground, (255 * a + opacity / 2) / opacity), opacity);
}

// These brushes are CPU-side, used only to populate a missing texture. Coordinates
// in the landscape are relative to the horizon crop. No world data or game RNG.
struct Canvas {
    int sizeX, sizeY;
    std::vector<Ink> pixels;
    int ox{}, oy{};

    Canvas(int cols, int rows) : sizeX(cols), sizeY(rows), pixels(static_cast<std::size_t>(cols) * rows) {}

    SDL_Texture *upload(SDL_Renderer *renderer) const {
        auto *texture =
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, sizeX, sizeY);
        if (!texture)
            return nullptr;
        if (!SDL_UpdateTexture(texture, nullptr, pixels.data(), sizeX * static_cast<int>(sizeof(Ink))) ||
            !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND)) {
            SDL_DestroyTexture(texture);
            return nullptr;
        }
        return texture;
    }
    void rect(double x, double y, double cols, double rows, Ink color) {
        const int left = rounded(x) + ox, top = rounded(y) + oy;
        const int right = std::min(sizeX, left + rounded(cols)),
                  bottom = std::min(sizeY, top + rounded(rows));
        for (int j = std::max(0, top); j < bottom; ++j)
            for (int i = std::max(0, left); i < right; ++i) {
                auto &pixel = pixels[j * sizeX + i];
                pixel = over(pixel, color);
            }
    }
    void line(double x, double y, double x2, double y2, Ink color, double size = 1) {
        const auto steps = std::max({1.0, std::abs(x2 - x), std::abs(y2 - y)});
        for (int i = 0; i <= steps; ++i)
            rect(x + (x2 - x) * i / steps, y + (y2 - y) * i / steps, size, size, color);
    }
    void oval(int x, int y, int rx, int ry, Ink color) {
        for (int j = -ry; j <= ry; ++j) {
            const int extent = rounded(rx * std::sqrt(1.0 - double(j * j) / (ry * ry)));
            rect(x - extent, y + j, 2 * extent + 1, 1, color);
        }
    }
    template <std::size_t N> void polygon(const int (&coords)[N], Ink color) {
        static_assert(N % 2 == 0 && N >= 6);
        int top = coords[1], bottom = top;
        for (std::size_t i = 3; i < N; i += 2) {
            top = std::min(top, coords[i]);
            bottom = std::max(bottom, coords[i]);
        }
        for (int y = top; y < bottom; ++y) {
            std::array<int, N / 2> crossings{};
            std::size_t count = 0;
            for (std::size_t i = 0; i < N; i += 2) {
                const auto k = (i + 2) % N;
                const int y0 = coords[i + 1], y1 = coords[k + 1];
                if ((y0 <= y) == (y1 <= y))
                    continue;
                crossings[count++] =
                    rounded(coords[i] + (coords[k] - coords[i]) * double(y - y0) / (y1 - y0));
            }
            std::sort(crossings.begin(), crossings.begin() + count);
            for (std::size_t i = 0; i + 1 < count; i += 2)
                rect(crossings[i], y, crossings[i + 1] - crossings[i] + 1, 1, color);
        }
    }
    void drawTraveller();
};

struct Palette {
    Ink zenith, cloud, sky, glow, distant, mid, nearTone, shade, dark, light, ground, shine;
};
constexpr Palette palettes[] = {
    {0xff50595au, 0xff656e6bu, 0xff8f9990u, 0xffd1be91u, 0xff82887bu, 0xff626961u, 0xff3e4945u, 0xff313532u,
     0xff1a2021u, 0xffecc97cu, 0xff57574eu, 0xffd7d3acu},
    {0xff445864u, 0xff5e7178u, 0xff82969bu, 0xffd6c7a2u, 0xff7c9294u, 0xff607779u, 0xff405257u, 0xff26363bu,
     0xff17232au, 0xffe8b470u, 0xff555f5fu, 0xffdadbd1u},
    {0xff584744u, 0xff755348u, 0xffbc7654u, 0xffecab68u, 0xffa16a50u, 0xff77564au, 0xff52423bu, 0xff362c2cu,
     0xff201f20u, 0xffff9b54u, 0xff65534du, 0xffedb378u},
    {0xff483f41u, 0xff87554bu, 0xffcd7350u, 0xffffcf83u, 0xffc57b51u, 0xff955444u, 0xff563a34u, 0xff302928u,
     0xff191e20u, 0xffffb05cu, 0xff644b3du, 0xfffc9755u},
    {0xff504c56u, 0xff706372u, 0xff958689u, 0xffe4bd9au, 0xff897878u, 0xff675e61u, 0xff51474eu, 0xff353036u,
     0xff211f25u, 0xffffa579u, 0xff605858u, 0xffdfbaa2u}};
struct Landscape : Canvas, Palette {
    static constexpr Ink rust = 0xff913d2c, amber = 0xffca7142, steel = 0xff625b4f, ash = 0xffbba78b;
    std::uint32_t seed;
    int id;
    explicit Landscape(int scene)
        : Canvas(width, height), Palette(palettes[scene]),
          seed(449036u + 1001u * static_cast<unsigned>(scene)), id(scene) {
        ox = 52;
        oy = 40;
        skyline();
        road();
        landmarks();
        foreground();
        ox = oy = 0;
        for (int y = 0; y < height; ++y) {
            const double t = std::max(0., (y - 78) / 96.);
            rect(0, y, width, 1, alpha(0x090c0e, rounded(255 * std::min(.88, t * t * .95))));
        }
        for (int x = 0; x < 174; ++x) {
            const double t = 1 - x / 174.;
            rect(x, 0, 1, height, alpha(0x090b0d, rounded(255 * t * t * .72)));
        }
        for (int y = 0; y < 30; ++y)
            rect(0, y, width, 1, alpha(0x0c0e11, rounded(255 * .38 * (1 - y / 30.))));
    }

    int rng(int lower, int upper) {
        seed = seed * 1664525u + 1013904223u;
        return lower + static_cast<int>((static_cast<std::uint64_t>(seed) * (upper - lower + 1)) >> 32);
    }
    template <typename T> T pick(std::initializer_list<T> list) {
        return list.begin()[rng(0, static_cast<int>(list.size()) - 1)];
    }
    void speck(int x, int y, int cols, int rows, int n, std::initializer_list<Ink> colors, int maxSize = 2) {
        for (int i = 0; i < n; ++i) {
            const int left = rng(x, x + cols - 1), top = rng(y, y + rows - 1), size = rng(1, maxSize);
            rect(left, top, size, 1, pick(colors));
        }
    }
    void puffs(int x, int y, int span, int depth, Ink color) {
        for (int i = 0; i < span / 3; ++i) {
            const int u = rng(-span, span);
            const int dy = rng(0, int(depth * (1 - std::abs(double(u) / span))));
            const int cols = rng(3, 14), rows = rng(1, 4);
            rect(x + u, y - dy, cols, rows, color);
        }
    }
    void cable(int x, int y, int x2, int y2, int bow, Ink color) {
        for (int i = x; i <= x2; ++i) {
            const double u = double(i - x) / (x2 - x);
            rect(i, y + u * (y2 - y) + 4 * u * (1 - u) * bow, 1, 1, color);
        }
    }
    void flare(double x, double y, Ink color) {
        rect(x - 3, y, 7, 1, alpha(color, 0x62));
        rect(x - 1, y - 1, 3, 3, alpha(color, 0x42));
        rect(x, y, 2, 1, color);
    }
    void smoke(int x, int y, int count) {
        for (int i = 0; i < count; ++i) {
            const int left = x - i * 2 + rng(-6, 5), cols = 4 + rng(1, 7), rows = rng(2, 4);
            rect(left, y - i, cols, rows, alpha(nearTone, 0x50));
            if (i % 4 == 0)
                puffs(x - i * 2, y - i, 12, 4, alpha(shade, 0x38));
        }
    }
    void skyline() {
        static constexpr int suns[] = {96, 188, 112, 128, 81};
        const int sunX = suns[id];
        rect(-64, -48, 390, 205, dark);
        const Ink dawn = id == 3 ? 0xff263038u : id == 4 ? 0xff292736u : 0xff243038u;
        const Ink band[] = {dawn, zenith, cloud, sky, shine, glow};
        for (int y = -44; y < 68; y += 2) {
            const double t = std::min(4.999, (y + 44) / 19.);
            const auto i = static_cast<int>(t);
            rect(-64, y, 380, 2, mix(band[i], band[i + 1], rounded((t - i) * 255)));
        }
        for (int i = 0; i < 43; i++) {
            int x = rng(-40, 299), y = rng(-43, 24), w = rng(6, 43);
            if (x > 97 && x < 166 && y > 12)
                continue;
            puffs(x, y + 2, w, 1, alpha((y > 0 ? shine : sky), 0x91));
            puffs(x, y, w, rng(2, 6), y < 0 ? alpha(zenith, 0xb0) : alpha(cloud, 0xaa));
        }
        for (int i = 0; i < 13; i++) {
            int x = pick({rng(19, 74), rng(195, 260)}), y = rng(-22, 18);
            puffs(x, y, 45, 10, alpha(zenith, 0x6e));
        }
        for (int i = 0; i < 22; i++) {
            int x = rng(18, 280), y = rng(15, 41);
            rect(x, y, rng(4, 21), 1, alpha(shine, 0xbd));
        }
        for (int k = 46; k >= 12; k -= 5)
            oval(sunX, 24, k + 4, k, alpha(light, 0x18));
        oval(sunX, 24, 10, 10, 0xffffe3a2u);
        oval(sunX, 24, 9, 9, 0xfffff0bdu);
        rect(sunX - 23, 29, 25, 1, shine);
        rect(sunX - 5, 31, 21, 1, shine);
        speck(56, 10, 145, 32, 55, {alpha(shine, 0x80), alpha(glow, 0x54)}, 8);
        constexpr int birds[][2] = {{87, 4}, {95, 1}, {102, 6}, {91, 8}, {157, 13}, {163, 10}};
        for (const auto &[x, y] : birds) {
            rect(x, y, 2, 1, shade);
            rect(x + 2, y + 1, 1, 1, shade);
            rect(x + 3, y, 1, 1, shade);
        }

        for (int row = 0; row < 2; row++)
            for (int x = -3; x < 288;) {
                const int h = rng(4, 17) + rounded(std::abs(x - sunX) * .066), w = rng(6, 16);
                block(x, 61 + 8 * row - h, w, h + 4, row ? mid : distant, row ? nearTone : mid);
                x += w + rng(-2, 2);
            }
        rect(0, 56, 288, 13, alpha(glow, 0x23));
        if (id != 4)
            crane(66, 31, 34, 38, mid);
    }
    void block(int x, int y, int w, int h, Ink l, Ink d) {
        rect(x, y, w, h, l);
        rect(x, y, std::floor(w * .32), h, d);
        rect(x + 3, y - 2, std::max(3, w - 7), 2, l);
        if (rng(0, 1))
            rect(x + 2, y - rng(3, 6), 1, 6, l);
        for (int t = y + 2; t < y + h - 2; t += 4)
            for (int j = x + 1; j < x + w - 1; j += 3)
                if (rng(0, 3))
                    rect(j, t, 1, 2, pick({d, d, d, l, alpha(glow, 0x88)}));
    }
    void crane(int x, int y, int w, int h, Ink c) {
        int end = x + w;
        rect(x, y, 2, h, c);
        rect(x - 10, y + 3, w + 10, 2, c);
        line(x - 9, y + 3, x, y - 3, c);
        line(x, y - 3, end, y + 3, c);
        rect(end - 3, y + 4, 1, 8, c);
        rect(end - 4, y + 12, 2, 2, c);
        rect(x - 9, y + 4, 6, 3, c);
        rect(x - 2, y, 5, 5, c);
    }
    void pole(int x, int y, int h, int z, Ink col) {
        line(x, y, x - z, y + h, col, z);
        for (int j = 0; j < 2; j++) {
            int a = y + 3 * z + 4 * j;
            rect(x - 4 * z, a, z * 9, z, col);
            for (int m : {-3, -1, 2, 4})
                rect(x + m * z, a - 2, z, 2, col);
        }
        rect(x - 1, y + 9 * z, 3 * z, 3 * z, col);
        line(x - 4 * z, y + 4 * z, x, y + 8 * z, col);
    }
    void mound(int x, int y, int w, int h, Ink c) {
        for (int i = 0; i < w * 2; i++) {
            int u = rng(-w, w);
            double k = 1 - std::abs(double(u) / w);
            int v = y - rng(0, static_cast<int>(std::ceil(k * h)));
            rect(x + u, v, rng(1, 4), h + 1, c);
        }
    }
    void pine(int x, int y, int h, Ink c) {
        rect(x, y - h, 1, h, c);
        for (int j = 3; j < h; j += 2) {
            int w = static_cast<int>(j * .22);
            rect(x - w, y - h + j, 2 * w + 1, 2, c);
            const int dx = rng(-w, w);
            rect(x + dx, y - h + j - 1, rng(1, 3), 2, c);
        }
    }
    void fence(int x, int x2, int y, int h, Ink c) {
        for (int j = x; j < x2; j += 9) {
            rect(j, y - h, 1, h, c);
            line(j, y - h, j - 2, y - h - 4, c);
        }
        for (int j = 0; j < 3; j++)
            rect(x, y - h - 3 + j * 2, x2 - x, 1, c);
        for (int i = x; i < x2; i += 4) {
            for (int p = 0; p < h; p++) {
                rect(i + p % 4, y - h + p, 1, 1, alpha(c, 0xa8));
                rect(i + 3 - p % 4, y - h + p, 1, 1, alpha(c, 0xc0));
            }
        }
    }
    void tower(int x, int y, double z) {
        auto r = [&](int a, int b, int c, int d, Ink col) { rect(x + a * z, y + b * z, c * z, d * z, col); };
        for (int j : {0, 12}) {
            r(j, 14, 2, 26, dark);
            r(j + 1, 15, 1, 23, nearTone);
        }
        for (int d = 15; d <= 33; d += 9) {
            line(x, y + d * z, x + 13 * z, y + (d + 9) * z, dark, z);
            line(x + 13 * z, y + d * z, x, y + (d + 9) * z, dark, z);
        }
        r(-3, 2, 20, 11, dark);
        r(-2, 3, 18, 4, nearTone);
        const Ink panes[] = {shade, sky, light, mid};
        for (int j = 0; j < 4; j++)
            r(-2 + 5 * j, 3, 3, 4, panes[j]);
        r(-4, 1, 22, 2, dark);
        r(-3, 0, 20, 1, nearTone);
        r(-3, 8, 20, 4, shade);
        r(-3, 8, 19, 1, steel);
        r(-3, 9, 20, 1, rust);
        r(-6, 13, 26, 2, dark);
        r(-5, 10, 1, 4, dark);
        r(18, 10, 1, 4, dark);
        r(-5, 10, 24, 1, dark);
        r(4, -6, 1, 7, dark);
        r(2, -4, 5, 1, shade);
        r(13, -3, 1, 4, dark);
        r(13, -4, 1, 1, 0xfff8593au);
        r(5, 12, 4, 1, light);
        flare(x + 6 * z, y + 12 * z, light);
    }
    void warehouse(int x, int y, int w, int h, Ink col) {
        rect(x, y, w, h, col);
        polygon({x - 3, y, x + (w / 2), y - 12, x + w + 3, y}, shade);
        line(x - 3, y, x + (w / 2), y - 12, dark, 2);
        line(x + (w / 2), y - 12, x + w + 3, y, dark, 2);
        for (int j = x + 2; j < x + w - 3; j += 3)
            rect(j, y, 1, h, alpha(shade, 0xaf));
        rect(x - 1, y, w + 2, 2, dark);
        rect(x + 3, y + 4, w - 6, 7, shade);
        for (int i = x + 4; i < x + w - 4; i += 4)
            rect(i, y + 5, 3, 4, pick({mid, ground, dark, nearTone}));
        for (int j = x + 4; j < x + w - 19; j += 23) {
            rect(j, y + 14, 20, h - 13, dark);
            for (int a = 0; a < rng(1, 4); a++)
                rect(j + 1, y + 15 + a * 2, 18, 1, nearTone);
            rect(j + 6, y + 12, 6, 1, light);
        }
    }
    void gate() {
        tower(197, 19, 1.55);
        warehouse(228, 46, 62, 29, shade);
        // Rusty steel roof with a broken fascia over the abandoned exchange point.
        rect(158, 47, 4, 23, shade);
        rect(160, 48, 1, 21, mid);
        rect(112, 47, 3, 23, shade);
        rect(93, 44, 104, 4, dark);
        rect(91, 38, 108, 7, shade);
        rect(92, 38, 105, 1, ash);
        rect(93, 39, 104, 4, rust);
        speck(93, 39, 102, 4, 98, {alpha(amber, 0x98), alpha(nearTone, 0xa0), alpha(shade, 0xaa)}, 2);
        rect(88, 44, 113, 1, steel);
        rect(91, 46, 106, 1, nearTone);
        rect(125, 40, 35, 2, shade);
        for (int j = 0; j < 4; j++)
            rect(129 + 6 * j, 40, 3, 2, ash);
        for (int k : {120, 150, 178}) {
            rect(k - 4, 47, 7, 1, light);
            flare(k, 48, light);
        }
        rect(166, 52, 21, 20, nearTone);
        rect(164, 50, 26, 3, shade);
        rect(166, 55, 20, 8, dark);
        rect(168, 56, 6, 5, mid);
        rect(175, 56, 4, 6, steel);
        rect(180, 56, 5, 5, shade);
        rect(166, 65, 21, 2, rust);
        rect(169, 64, 4, 8, dark);
        rect(170, 64, 2, 2, amber);
        rect(173, 67, 10, 5, shade);
        rect(194, 48, 7, 27, shade);
        rect(191, 45, 12, 3, dark);
        rect(193, 48, 2, 19, steel);
        rect(120, 62, 3, 11, dark);
        rect(121, 63, 1, 8, rust);
        rect(122, 64, 46, 2, ash);
        for (int j = 123; j < 166; j += 6)
            rect(j, 64, 3, 2, rust);
        rect(163, 62, 3, 10, shade);
        flare(163, 61, 0xffff5d32u);
        fence(195, 271, 75, 11, dark);
        warehouse(-8, 43, 74, 32, shade);
        fence(33, 96, 73, 14, shade);
    }
    void truck(int x, int y, bool large) {
        const int w = large ? 47 : 36, h = large ? 19 : 14;
        rect(x + 2, y - 6, w - 2, 6, dark);
        rect(x, y - h, w - 12, h - 4, shade);
        rect(x + 1, y - h + 1, w - 14, h - 6, nearTone);
        rect(x + 1, y - h, w - 14, 2, steel);
        rect(x, y - h + 5, w - 12, 2, rust);
        for (int i = 0; i < w - 15; i += 5)
            rect(x + i, y - h + 1, 1, h - 5, shade);
        polygon({x + w - 14, y - 12, x + w - 6, y - 12, x + w - 2, y - 7, x + w, y - 6, x + w, y - 2,
                 x + w - 14, y - 2},
                shade);
        rect(x + w - 13, y - 12, 7, 1, ash);
        rect(x + w - 12, y - 10, 6, 4, dark);
        rect(x + w - 11, y - 10, 3, 2, steel);
        line(x + w - 6, y - 11, x + w - 3, y - 7, steel);
        rect(x + w - 6, y - 6, 6, 1, steel);
        rect(x + w - 2, y - 5, 2, 1, shine);
        rect(x + w - 14, y - 5, 6, 1, mid);
        for (int j : {6, 12, w - 7}) {
            oval(x + j, y - 1, 3, 3, dark);
            rect(x + j - 1, y - 2, 2, 2, nearTone);
        }
        rect(x, y - 4, 2, 1, 0xffc84b2au);
    }
    void barrier(int x, int y, int w) {
        rect(x - 2, y - 2, w + 4, 2, dark);
        rect(x, y - 6, w, 5, shade);
        rect(x, y - 6, w, 1, ash);
        for (int i = x + 2; i < x + w - 2; i += 6) {
            line(i, y - 5, i - 2, y - 2, rust, 2);
            line(i + 2, y - 5, i, y - 2, ash, 2);
        }
        rect(x, y, w, 1, dark);
    }
    void twig(int x, int y, int u, int v, int w, Ink c) {
        line(x, y, u, v, c, w);
        if (w > 1) {
            for (int i = 0; i < 3; i++) {
                const int nextX = u + rng(-15, 12);
                twig(u, v, nextX, v - rng(2, 15), w - 1, c);
            }
        } else if (rng(0, 1)) {
            for (int j = 0; j < 10; j++) {
                const int leafX = u + rng(-4, 4), leafY = v + rng(-3, 4), span = rng(1, 4);
                rect(leafX, leafY, span, rng(1, 2), c);
            }
        }
    }
    void road() {
        for (int i = 0; i < 4; i++) {
            int x = 104 + i * 10, y = 41 + i * 5;
            pole(x, y, 73 - y, 1, nearTone);
            if (i < 3)
                cable(x - 3, y + 2, x + 7, y + 7, 2, nearTone);
        }
        for (int j = 0; j < 2; j++)
            cable(4, 16 + 7 * j, 101, 43 + j * 4, 14, nearTone);
        // Asphalt and broken lane paint. The buildings and vehicles are illustrations, not layouts.
        rect(0, 66, 288, 83, shade);
        polygon({136, 66, 155, 66, 330, 140, -10, 140}, ground);
        for (int i = 0; i < 274; i++) {
            int y = rng(66, 131), x = rng(4, 282);
            const int span = rng(2, 18);
            rect(
                x, y, span, 1,
                pick({alpha(shade, 0x85), alpha(dark, 0x60), mid, alpha(nearTone, 0xad), alpha(glow, 0x28)}));
        }
        for (int x : {60, 212}) {
            line(144, 67, x, 110, mid);
            line(143, 68, x - 5, 111, mid);
        }
        for (int i = 0; i < 5; i++) {
            const int y = 68 + 2 * i * i;
            polygon({static_cast<int>(144 - i * .6), y, static_cast<int>(145 - i * .4), y,
                     static_cast<int>(146 - i * .5), y + i + 2, 143 - i, y + i + 2},
                    ash);
        }
        for (int i = 0; i < 76; i++) {
            int y = rng(71, 119);
            double x = 132 - rng(-5, 8) - (y - 75) * .45;
            const int span = rng(1, 13);
            rect(x, y, span, 1, pick({sky, alpha(glow, 0x96), alpha(shine, 0x55), nearTone}));
        }
        for (int i = 0; i < 12; i++) {
            int x = rng(0, 287), y = rng(79, 111);
            line(x, y, x + 9, y + 1, shade);
            line(x + 9, y + 1, x + 18, y - 2, shade);
        }
    }
    void landmarks() {
        for (int i = 0; i < 13; i++) {
            const int x = pick({rng(2, 91), rng(186, 286)}), h = rng(9, 26);
            pine(x, 70, h, pick({mid, nearTone, shade}));
        }
        constexpr int hospital[][3] = {{12, 43, 73}, {147, 20, 86}, {220, 31, 67}, {90, 36, 60}};
        switch (id) {
        case 0:
            warehouse(-2, 32, 102, 45, nearTone);
            warehouse(80, 48, 46, 23, shade);
            warehouse(176, 40, 98, 42, nearTone);
            for (int j = 0; j < 2; j++) {
                rect(43 + 3 * j, 58 + 8 * j, 43, 9, shade);
                rect(43 + 3 * j, 58 + 8 * j, 40, 7, j ? rust : steel);
                for (int m = 0; m < 39; m += 4)
                    rect(44 + 3 * j + m, 58 + 8 * j, 1, 7, shade);
            }
            fence(175, 280, 76, 13, dark);
            break;
        case 1:
            rect(0, 62, 288, 6, sky);
            speck(0, 62, 288, 6, 95, {ash, mid, nearTone}, 7);
            for (int x : {75, 214}) {
                for (int a : {0, 10}) {
                    rect(x + a, 19, 4, 48, shade);
                    rect(x + a, 19, 1, 42, steel);
                }
                rect(x - 1, 19, 16, 6, shade);
                rect(x, 35, 14, 3, shade);
            }
            cable(0, 32, 77, 20, 9, shade);
            cable(76, 20, 214, 20, 28, shade);
            cable(214, 20, 288, 31, 10, shade);
            for (int x = 80; x < 214; x += 7) {
                double u = (x - 76) / 138., y = 21 + 111 * u * (1 - u);
                rect(x, y, 1, 59 - y, nearTone);
            }
            rect(0, 58, 288, 4, shade);
            tower(188, 29, 1.1);
            rect(117, 58, 12, 11, shade);
            rect(116, 56, 15, 3, dark);
            rect(119, 60, 9, 3, sky);
            fence(178, 284, 76, 8, dark);
            break;
        case 2:
            for (int j = 0; j < 3; j++) {
                int x = 181 + 22 * j, y = 16 + j * 4;
                rect(x, y, 11, 50, shade);
                rect(x, y, 3, 50, nearTone);
                rect(x - 1, y, 13, 3, dark);
                for (int k = 0; k < 3; k++)
                    rect(x, y + 5 + k * 9, 11, 4, rust);
                smoke(x + 5, y, 17);
            }
            warehouse(-10, 39, 83, 40, shade);
            warehouse(143, 53, 74, 22, nearTone);
            warehouse(197, 43, 90, 34, shade);
            for (int j = 0; j < 3; j++) {
                int x = 53 + 19 * j;
                oval(x, 44, 10, 6, steel);
                rect(x - 10, 44, 20, 27, nearTone);
                rect(x - 6, 44, 3, 27, steel);
                rect(x - 10, 48, 20, 3, rust);
                rect(x - 10, 61, 20, 1, shade);
            }
            fence(54, 132, 73, 12, dark);
            break;
        case 3:
            gate();
            break;
        case 4:
            for (const auto &[x, y, w] : hospital) {
                rect(x, y, w, 50, nearTone);
                rect(x + 2, y + 1, w - 12, 49, steel);
                rect(x + 6, y - 4, 26, 4, nearTone);
                rect(x - 1, y, w + 2, 1, ash);
                for (int a = y + 4; a < 63; a += 8) {
                    rect(x + 2, a - 1, w - 12, 6, shade);
                    for (int m = x + 4; m < x + w - 14; m += 7)
                        rect(m, a, 5, 4, pick({mid, nearTone, dark, dark, sky}));
                }
            }
            rect(183, 18, 23, 24, shade);
            rect(186, 27, 17, 6, 0xffcf4c37u);
            rect(191, 22, 6, 16, 0xffcf4c37u);
            rect(130, 55, 27, 17, dark);
            rect(122, 52, 43, 5, rust);
            rect(123, 52, 41, 1, ash);
            rect(133, 58, 20, 1, light);
            fence(181, 279, 77, 13, dark);
            break;
        }
    }
    void foreground() {
        for (int i = 0; i < 16; i++) {
            int x = pick({rng(-8, 79), rng(205, 288)});
            const int y = rng(60, 73), w = rng(6, 19), h = rng(4, 9);
            mound(x, y, w, h, pick({shade, nearTone, dark}));
        }
        truck(id == 1 ? 29 : 64, id == 1 ? 75 : 78, id == 0 || id == 4);
        barrier(97, 79, 25);
        barrier(167, 76, 18);
        barrier(194, 82, 32);
        for (int x : {19, 250}) {
            pole(x, 7, 78, 2, dark);
            line(x - 2, 12, x - 2, 74, nearTone);
            rect(x - 6, 33, 9, 10, shade);
            rect(x - 6, 33, 2, 10, steel);
            cable(x - 15, 0, x - 4, 13, 4, dark);
        }
        cable(-4, 6, 24, 12, 3, dark);
        cable(24, 12, 100, 42, 20, dark);
        cable(255, 12, 293, 5, 4, dark);
        cable(14, -18, 243, -10, 24, dark);
        cable(14, -16, 243, -7, 24, shade);
        cable(206, 16, 251, 11, 8, shade);
        for (int i = 0; i < 4; i++) {
            int x = 234 + i * 11;
            line(x, 40 - i * 2, x - 3, 82, dark, 2);
            rect(x - 1, 42 - i * 2, 2, 9, nearTone);
        }
        for (int i = 0; i < 3; i++)
            cable(222, 39 + i * 4, 293, 26 + i * 3, 3, dark);
        fence(237, 287, 79, 25, dark);
        fence(0, 53, 81, 26, dark);
        for (int i = 0; i < 25; i++) {
            const int x = pick({rng(-3, 59), rng(209, 288)}), y = rng(77, 99);
            mound(x, y, 19, rng(4, 9), dark);
            for (int j = 0; j < 4; j++) {
                int u = x + rng(-8, 8);
                const int x2 = u + rng(-7, 6), y2 = y - rng(2, 12);
                line(u, y + 6, x2, y2, pick({dark, shade, dark, nearTone}));
            }
        }
        for (int j = 0; j < 86; j++) {
            int x = rng(0, 283), y = rng(82, 111);
            const int w = rng(1, 5), h = rng(1, 2);
            rect(x, y, w, h, pick({dark, shade, shade}));
            if (j % 4 == 0)
                rect(x, y, 2, 1, steel);
        }
        // Torn signal flag.
        rect(58, 30, 2, 46, dark);
        polygon({60, 31, 69, 33, 78, 32, 83, 35, 74, 36, 79, 38, 69, 40, 60, 38}, rust);
        rect(62, 32, 5, 1, amber);
        rect(69, 34, 3, 5, 0xff622f26u);
        rect(59, 31, 1, 8, steel);
        // Disused building in silhouette. Keep the left side quiet behind the selection.
        constexpr Ink coal = 0xff121619u, black = 0xff0c1012u, rusty = 0xff3c2e26u;
        rect(-64, 3, 63, 155, black);
        rect(-61, 11, 91, 136, coal);
        polygon({-64, -49, -23, -45, 8, -29, 39, -21, 46, -15, 29, -14, 28, 0, -50, 12}, coal);
        rect(-59, -20, 103, 3, black);
        rect(-33, -17, 62, 26, black);
        rect(19, -11, 7, 72, coal);
        for (int i = 0; i < 12; i++) {
            int x = rng(-34, 27);
            const int size = rng(1, 3);
            rect(x, -21, size, rng(8, 41), black);
        }
        line(-54, 7, 34, 10, black, 3);
        line(24, 5, 42, -16, black, 2);
        rect(27, -7, 1, 49, shade);
        for (int i = 0; i < 3; i++) {
            rect(-48, 21 + i * 19, 77, 3, black);
            rect(-45, 24 + i * 19, 68, 9, 0xff141819u);
            for (int k = 0; k < 6; k++) {
                rect(-46 + k * 11, 25 + i * 19, 9, 8, black);
                if (i != 1)
                    rect(-46 + k * 11, 25 + i * 19, 7, 1, shade);
            }
        }
        rect(-12, 3, 6, 68, black);
        rect(28, 8, 1, 70, nearTone);
        rect(-15, 3, 52, 3, black);
        rect(-33, 60, 92, 54, coal);
        rect(-50, 87, 142, 49, black);
        // Weathered sign, hanging cables, broken street lamp.
        line(18, 8, 58, 12, black, 2);
        line(19, 15, 57, 13, black, 2);
        line(31, 20, 51, 14, black, 1);
        polygon({36, 10, 57, 11, 57, 38, 36, 36}, dark);
        polygon({37, 12, 55, 13, 55, 36, 37, 34}, rusty);
        rect(39, 15, 14, 18, coal);
        rect(39, 21, 14, 4, 0xff632c26u);
        speck(36, 11, 20, 24, 62, {coal, dark, 0x3b7f4b32u}, 1);
        for (int i = 0; i < 3; i++)
            cable(28, -16 + i * 6, 201, -51 + i * 14, 24 + i * 4, coal);
        cable(188, -45, 287, 1, 21, coal);
        cable(191, -45, 286, -2, 22, dark);
        line(262, 63, 258, 8, coal, 2);
        line(258, 8, 255, 1, coal, 2);
        line(256, 2, 244, -2, coal, 2);
        rect(237, -2, 9, 3, coal);
        rect(237, 1, 7, 1, amber);
        // Framing brush, jagged weeds and autumn foliage.

        for (int i = 0; i < 10; i++) {
            const int x = rng(0, 65), y = rng(81, 109), u = rng(19, 78), v = rng(57, 85), w = rng(1, 3);
            twig(x, y, u, v, w, pick({dark, coal, coal}));
        }
        for (int i = 0; i < 6; i++) {
            const int x = rng(259, 290), u = rng(244, 275), v = rng(7, 48);
            twig(x, 73, u, v, rng(1, 3), coal);
        }
        for (int i = 0; i < 120; i++) {
            int x = rng(-38, 279),
                y = 105 + rounded(24 * std::max(0., 1 - std::abs(x - 144) / 66.)) + rng(-8, 16);
            if (x < 67)
                y -= 12;
            if (x < 34)
                y -= 12;
            mound(x, y, 13, 6, black);
            rect(x - 9, y + 5, 20, 70, black);
            for (int j = 0; j < 3; j++) {
                int xx = x + rng(-6, 6);
                const int x2 = xx + rng(-4, 6), y2 = y - rng(2, 12);
                line(xx, y, x2, y2, pick({black, dark, coal}));
            }
        }
        for (int i = 0; i < 3; i++) {
            int x = 67 + i * 6;
            line(x, 81, x - i * 2, 128, black, 2);
            rect(x, 79, 1, 13, nearTone);
        }
        for (int j = 0; j < 32; j++) {
            int x = rng(88, 194), y = rng(103, 128);
            const int span = rng(2, 16);
            rect(x, y, span, 1, pick({shade, nearTone, alpha(mid, 0x80), alpha(dark, 0x80)}));
        }
        speck(-56, -38, 328, 180, 1800, {alpha(dark, 0x1c), alpha(ash, 0x0b)}, 1);
    }
};
void Canvas::drawTraveller() {
    constexpr Ink a = 0xff0a0e10u, coat = 0xff202321u, light = 0xffb67552u, fold = 0xff343230u,
                  canvas = 0xff3a382cu, canvas2 = 0xff565143u, edgeLight = 0xffec9e5bu, faded = 0xff7f5138u,
                  bag = 0xff25291fu, r = 0xff913f2du;
    // boots and trousers
    polygon({13, 39, 31, 39, 33, 49, 32, 57, 35, 65, 35, 76, 38, 79, 37, 81, 27, 81, 26, 69, 23,
             61, 21, 50, 18, 63, 16, 74, 15, 79, 4,  79, 4,  77, 9,  74, 9,  63, 11, 55, 10, 48},
            a);
    polygon({12, 45, 21, 46, 17, 54, 16, 59, 13, 61, 14, 68, 11, 74, 10, 65, 12, 60, 11, 57, 12, 51}, coat);
    polygon({24, 48, 29, 49, 30, 56, 28, 58, 31, 61, 29, 65, 31, 73, 29, 77, 27, 67, 24, 60}, coat);
    rect(10, 50, 5, 6, fold);
    rect(10, 51, 5, 1, a);
    rect(14, 56, 4, 1, fold);
    rect(10, 64, 4, 2, fold);
    line(11, 59, 9, 71, faded);
    rect(11, 46, 1, 10, light);
    line(24, 55, 26, 63, fold);
    rect(27, 68, 5, 1, fold);
    rect(6, 76, 5, 1, fold);
    rect(27, 76, 5, 1, fold);
    rect(13, 49, 1, 4, faded);
    // hood, ear and collar
    polygon({14, 12, 12, 7, 14, 3, 17, 1, 24, 1, 28, 4, 29, 10, 26, 16, 31, 19, 12, 19, 14, 15}, a);
    polygon({13, 8, 14, 4, 18, 2, 23, 2, 25, 4, 18, 5, 16, 9, 16, 13, 14, 11}, fold);
    rect(14, 9, 2, 5, 0xff834733u);
    rect(13, 10, 1, 2, light);
    line(13, 7, 14, 4, edgeLight);
    rect(15, 3, 3, 1, light);
    rect(17, 1, 6, 1, light);
    rect(14, 8, 4, 1, a);
    rect(16, 14, 11, 4, 0xff311e18u);
    rect(13, 15, 7, 2, r);
    rect(14, 15, 4, 1, 0xffdf5d3eu);
    rect(24, 16, 6, 2, r);
    // jacket, arms, and ragged armband
    polygon({12, 16, 28, 16, 34, 20, 36, 30, 37, 34, 36, 44, 38, 48, 36, 52, 33, 51, 31,
             46, 31, 48, 11, 47, 10, 44, 9,  49, 6,  49, 5,  45, 6,  42, 5,  35, 7,  22},
            a);
    polygon({12, 17, 15, 18, 13, 25, 11, 36, 8, 40, 6, 36, 7, 31, 7, 23}, coat);
    line(7, 22, 11, 17, light);
    line(7, 22, 6, 33, faded);
    rect(6, 34, 2, 4, light);
    rect(6, 39, 1, 5, faded);
    rect(8, 24, 2, 4, fold);
    rect(7, 28, 6, 4, r);
    rect(7, 28, 4, 2, 0xffcf5637u);
    rect(6, 28, 2, 2, 0xffed8553u);
    rect(5, 31, 2, 5, r);
    rect(7, 34, 3, 1, fold);
    rect(6, 45, 1, 3, fold);
    polygon({30, 18, 34, 21, 35, 32, 33, 35, 35, 36, 35, 43, 32, 43, 31, 32}, coat);
    line(32, 22, 34, 27, fold);
    rect(32, 36, 2, 1, fold);
    // shoulder straps and rolled blanket
    rect(11, 20, 20, 26, a);
    rect(14, 18, 15, 11, bag);
    rect(16, 17, 9, 1, canvas2);
    rect(10, 20, 21, 7, a);
    rect(10, 20, 20, 4, canvas);
    rect(11, 19, 17, 2, canvas2);
    rect(11, 19, 7, 1, light);
    rect(10, 20, 1, 4, faded);
    rect(12, 22, 17, 1, bag);
    for (int x : {14, 24}) {
        rect(x, 19, 2, 7, a);
        rect(x, 19, 2, 1, fold);
    }
    // worn pack flap, side pockets and loops
    rect(13, 26, 16, 15, bag);
    rect(13, 26, 16, 6, canvas);
    rect(13, 26, 1, 6, light);
    rect(14, 26, 13, 1, canvas2);
    rect(18, 30, 6, 1, canvas2);
    rect(12, 32, 18, 2, a);
    rect(14, 34, 13, 6, canvas);
    rect(14, 34, 12, 1, canvas2);
    rect(10, 32, 3, 9, canvas);
    rect(10, 32, 1, 7, faded);
    rect(9, 35, 4, 1, a);
    rect(29, 31, 3, 10, coat);
    rect(29, 33, 3, 1, a);
    for (int m : {15, 25}) {
        rect(m, 28, 2, 10, a);
        rect(m, 31, 2, 2, 0xff706451u);
        rect(m, 32, 1, 1, light);
    }
    rect(13, 41, 16, 2, coat);
    rect(11, 43, 3, 2, faded);
    rect(15, 44, 6, 1, coat);
    rect(24, 42, 2, 3, bag);
}
// Shadows sit underneath the figure on the selection screen. Inside a dossier
// the scrim goes over the figure, keeping the text and footer legible.
SDL_Texture *overlay(SDL_Renderer *renderer, Mode mode) {
    Canvas layer(width, height);
    if (mode == Mode::Map) {
        layer.polygon({202, 140, 226, 138, 234, 140, 264, 154, 232, 150}, 0xb50d0e12);
        layer.oval(211, 140, 10, 2, 0xdc101013);
        layer.oval(229, 142, 8, 1, 0xcf101013);
        return layer.upload(renderer);
    }
    constexpr Ink charcoal = 0x0a0d0f;
    if (mode == Mode::Kit || mode == Mode::Intel) {
        for (int x = 0; x < 278; ++x) {
            const auto f = std::clamp((1110. - 4 * x - 2) / 430., 0., 1.);
            layer.rect(x, 0, 1, height, alpha(charcoal, rounded(255 * .93 * f)));
        }
        for (int y = 0; y < 68; ++y) {
            const auto f = 1. - y / 68.;
            layer.rect(0, y, width, 1, alpha(charcoal, rounded(255 * .65 * f * f)));
            layer.rect(0, height - y - 1, width, 1, alpha(charcoal, rounded(255 * .94 * std::pow(f, 1.7))));
        }
    } else {
        const bool closeUp = mode == Mode::Near;
        for (int x = 0; x < 270; ++x) {
            const auto f = std::min(1., (1080. - x * 4) / (closeUp ? 510. : 530.));
            layer.rect(x, 0, 1, height, alpha(charcoal, rounded(255 * (closeUp ? .75 : .9) * f)));
        }
        for (int y = 0; y < 68; ++y)
            layer.rect(0, height - y - 1, width, 1, alpha(charcoal, rounded(255 * .84 * (1. - y / 68.))));
    }
    return layer.upload(renderer);
}

bool drawLayer(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_FRect &dest = screen,
               Uint8 opacity = 255) {
    return texture && SDL_SetTextureAlphaMod(texture, opacity) &&
           SDL_RenderTexture(renderer, texture, nullptr, &dest);
}
void release(SDL_Texture *&texture) {
    if (texture)
        SDL_DestroyTexture(texture);
    texture = nullptr;
}
} // namespace

UiDeploymentScene::~UiDeploymentScene() {
    reset();
}

void UiDeploymentScene::reset() {
    for (auto &texture : panoramas_)
        release(texture);
    for (auto &texture : overlays_)
        release(texture);
    release(traveller_);
    release(dimmer_);
    renderer_ = nullptr;
}

bool UiDeploymentScene::draw(SDL_Renderer *renderer, int scene, Mode mode, float progress, int previous) {
    const auto valid = [this](int index) {
        return index >= 0 && static_cast<std::size_t>(index) < panoramas_.size();
    };
    if (!renderer || !valid(scene) || static_cast<std::size_t>(mode) >= overlays_.size())
        return false;
    if (renderer_ != renderer) {
        reset();
        renderer_ = renderer;
    }

    const auto panorama = [this](int index) {
        auto &texture = panoramas_[index];
        if (!texture)
            texture = Landscape(index).upload(renderer_);
        return texture;
    };
    if (!drawLayer(renderer, panorama(scene)))
        return false;
    if (progress < 1.f && valid(previous) && previous != scene) {
        const auto opacity = static_cast<Uint8>(rounded((1. - std::clamp(progress, 0.f, 1.f)) * 255.));
        if (!drawLayer(renderer, panorama(previous), screen, opacity))
            return false;
    }
    auto &shadows = overlays_[static_cast<std::size_t>(mode)];
    if (!shadows)
        shadows = overlay(renderer, mode);
    if (mode == Mode::Map || mode == Mode::Kit || mode == Mode::Near) {
        if (!traveller_) {
            Canvas sprite(44, 82);
            sprite.drawTraveller();
            traveller_ = sprite.upload(renderer);
        }
    }
    if (mode == Mode::Map) {
        return drawLayer(renderer, shadows) && drawLayer(renderer, traveller_, {796, 277, 160, 298});
    }
    if (!dimmer_) {
        Canvas solid(1, 1);
        solid.pixels.front() = 0xffffffffu;
        dimmer_ = solid.upload(renderer);
    }
    const Ink tint = mode == Mode::Kit     ? 0x360b0d0fu
                     : mode == Mode::Intel ? 0x300c1012u
                     : mode == Mode::Near  ? 0x580e1013u
                                           : 0x260e1013u;
    if (!dimmer_ ||
        !SDL_SetTextureColorMod(dimmer_, static_cast<Uint8>(tint >> 16), static_cast<Uint8>(tint >> 8),
                                static_cast<Uint8>(tint)) ||
        !drawLayer(renderer, dimmer_, screen, static_cast<Uint8>(tint >> 24)))
        return false;
    if (mode == Mode::Kit && !drawLayer(renderer, traveller_, {867, 147, 246, 458}))
        return false;
    if (mode == Mode::Near && !drawLayer(renderer, traveller_, {737, 146, 330, 615}))
        return false;
    return drawLayer(renderer, shadows);
}
