#include "ui_merchant_paint.h"

#include "texture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {
using Color = std::uint32_t;
constexpr int cell = 36;

// Rasterize the approved pixel layout once in logical coordinates. Solid colours
// use RGB, translucent paint uses ARGB. Opacity is only layered over opaque
// pixels here (the panel shadow and portraits are drawn onto clear pixels).
class Pixels {
  public:
    Pixels(int w, int h, int left = 0, int top = 0) : width(w), height(h), ox(left), oy(top), data(w * h) {}

    Texture upload(SDL_Renderer *renderer) const {
        Texture t(
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, width, height));
        if (!t.valid() || !SDL_UpdateTexture(t.get(), nullptr, data.data(), width * int(sizeof(Color))) ||
            !SDL_SetTextureScaleMode(t.get(), SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(t.get(), SDL_BLENDMODE_BLEND))
            return {};
        return t;
    }

    // Independent of gameplay RNG. Keep order identical on Windows and Linux.
    std::uint32_t seed = 928;
    std::uint32_t next() { return seed = seed * 1664525u + 1013904223u; }
    int rnd(int n) { return static_cast<int>((std::uint64_t(next()) * n) >> 32); }
    double unit() { return next() / 4294967296.; }

    void rect(int x, int y, int w, int h, Color c) {
        x -= ox;
        y -= oy;
        const int left = std::max(0, x), right = std::min(width, x + w), bottom = std::min(height, y + h);
        if (left >= right)
            return;
        const unsigned opacity = c >> 24;
        for (int row = std::max(0, y); row < bottom; ++row) {
            auto *p = data.data() + row * width;
            if (!opacity)
                std::fill(p + left, p + right, c | 0xff000000u);
            else
                for (int i = left; i < right; ++i)
                    p[i] = p[i] ? over(p[i], c, opacity) : c;
        }
    }
    void slope(int x, int y, int w, int h, Color light, Color dark, int t = 2) {
        rect(x, y, w, t, light);
        rect(x, y, t, h, light);
        rect(x, y + h - t, w, t, dark);
        rect(x + w - t, y, t, h, dark);
    }
    void edge(int x, int y, int w, int h, Color c, int t = 1) { slope(x, y, w, h, c, c, t); }
    void line(int x, int y, int a, int b, Color c, int t = 1) {
        const int dx = std::abs(a - x), sx = x < a ? 1 : -1, dy = -std::abs(b - y), sy = y < b ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            rect(x, y, t, t, c);
            if (x == a && y == b)
                break;
            const int m = 2 * err;
            if (m >= dy) {
                err += dy;
                x += sx;
            }
            if (m <= dx) {
                err += dx;
                y += sy;
            }
        }
    }
    void oval(int x, int y, int w, int h, Color c) {
        for (int i = 0; i < 2 * h; ++i) {
            const double z = (i + .5 - h) / h;
            const int half = static_cast<int>(std::round(w * std::sqrt(1 - z * z)));
            rect(x - half, y - h + i, 2 * half, 1, c);
        }
    }
    void polygon(std::initializer_list<int> xy, Color c) {
        std::vector<int> crosses;
        const int count = static_cast<int>(xy.size());
        const int *v = xy.begin();
        for (int y = 0; y < height; y++) {
            crosses.clear();
            for (int i = 0, j = count - 2; i < count; j = i, i += 2) {
                if ((v[j + 1] > y) != (v[i + 1] > y))
                    crosses.push_back(static_cast<int>(std::round(v[j] + (y + .5 - v[j + 1]) * (v[i] - v[j]) /
                                                                             double(v[i + 1] - v[j + 1]))));
            }
            std::sort(crosses.begin(), crosses.end());
            for (std::size_t i = 1; i < crosses.size(); i += 2)
                rect(crosses[i - 1], y, crosses[i] - crosses[i - 1], 1, c);
        }
    }
    void speck(int x, int y, int w, int h, int count, Color light = 0x23ffedc3, Color dark = 0x36090706) {
        for (int i = 0; i < count; i++) {
            const int z = 1 + rnd(3), u = x + rnd(w - z), v = y + rnd(h);
            rect(u, v, z, 1, rnd(2) ? dark : light);
        }
    }
    void grain(int range = 6) {
        // The board is almost a million pixels. Keep startup cheap on debug
        // builds too, especially the checked-iterator Windows runtime.
        auto *const end = data.data() + data.size();
        for (auto *pixel = data.data(); pixel != end; ++pixel) {
            const Color p = *pixel;
            if (!p)
                continue;
            const int amount = rnd(range + 1) - range / 2;
            const int r = int((p >> 16) & 255) + amount, g = int((p >> 8) & 255) + amount,
                      b = int(p & 255) + amount;
            if (static_cast<unsigned>(r | g | b) <= 255)
                *pixel = p + amount * 0x010101;
            else
                *pixel = (p & 0xff000000u) | (std::clamp(r, 0, 255) << 16) | (std::clamp(g, 0, 255) << 8) |
                         std::clamp(b, 0, 255);
        }
    }
    void cloth(int x, int y, int w, int h, Color c) {
        rect(x, y, w, h, c);
        for (int j = 0; j < h; j += 4)
            rect(x, y + j, w, 1, 0x18030706);
        for (int i = 0; i < w; i += 6)
            rect(x + i, y, 1, h, 0x06ffffff);
        speck(x, y, w, h, (w * h * 12 + 999) / 1000, 0x10ededce, 0x19000000);
    }
    void stitches(int x, int y, int w, int h, Color c) {
        for (int i = 0; i < w - 3; i += 10) {
            rect(x + i, y, 5, 2, c);
            rect(x + i, y + h - 2, 5, 2, c);
        }
        for (int i = 0; i < h - 3; i += 10) {
            rect(x, y + i, 2, 5, c);
            rect(x + w - 2, y + i, 2, 5, c);
        }
    }
    void stud(int x, int y, int radius = 3) {
        rect(x - radius, y - radius + 1, 2 * radius, 2 * radius - 2, 0x151512);
        rect(x - radius + 1, y - radius, 2 * radius - 2, 2 * radius, 0x151512);
        rect(x - radius + 1, y - radius + 1, 2 * radius - 2, 2 * radius - 2, 0x726956);
        rect(x - 1, y - radius + 1, 3, 1, 0xbbaa8a);
        rect(x - radius + 1, y - 1, 1, 2, 0x998e73);
        rect(x - 1, y - 1, 3, 2, 0x272623);
    }
    void stain(int x, int y, double n, unsigned opacity) {
        for (int i = 0; i < 72; ++i) {
            const double angle = unit() * 6.28318530718, r = unit(), size = unit();
            const double d = r * r * 54 * n;
            const int radius = 1 + int(size * size * size * 5 * n);
            const int u = x + int(std::lround(std::cos(angle) * d)),
                      v = y + int(std::lround(std::sin(angle) * d));
            const Color c = rnd(3) ? (0x53130f | ((opacity * 217 / 255) << 24))
                                   : (0x812419 | ((opacity * 160 / 255) << 24));
            oval(u, v, radius + 1, radius, c);
            if (i < 7)
                line(u, v, u - int(std::round(10 * n)), v + int(std::round(15 * n)),
                     0x681911 | ((opacity * 132 / 255) << 24), int(std::round(2 * n)));
        }
    }
    void bevel(int x, int y, int w, int h, Color c) {
        rect(x + 4, y + 7, w, h, 0x75090807);
        rect(x, y, w, h, c);
        edge(x, y, w, h, 0x0b0d0d, 2);
        slope(x + 2, y + 2, w - 4, h - 4, 0x615b4b, 0x24241f);
    }
    void grid(int x, int y, int cols, int rows, Color bg, Color rule) {
        if (cols <= 0 || rows <= 0)
            return;
        const int w = cell * cols, h = cell * rows;
        slope(x - 5, y - 5, w + 10, h + 10, 0x101210, 0x766e5a);
        rect(x - 3, y - 3, w + 6, h + 6, 0x141412);
        rect(x, y, w, h, bg);
        for (int i = 1; i < cols; i++)
            rect(x + i * cell - 1, y, 1, h, rule);
        for (int j = 1; j < rows; j++)
            rect(x, y + j * cell - 1, w, 1, rule);
    }
    void counter();
    void backpack();
    void warehouse();
    void portrait(bool masked);

  private:
    int width, height, ox, oy;
    std::vector<Color> data;
    static Color over(Color dst, Color src, unsigned a) {
        // Two channels at a time, with an empty byte between them.
        constexpr unsigned rb = 0x00ff00ffu, g = 0x0000ff00u;
        const unsigned b = 256 - a;
        return 0xff000000u | ((((src & rb) * a + (dst & rb) * b) >> 8) & rb) |
               ((((src & g) * a + (dst & g) * b) >> 8) & g);
    }
};

void Pixels::counter() {
    // Wide slats, shallow edge highlights, nicks and old glass rings.
    rect(0, 0, width, height, 0x151311);
    constexpr Color wood[] = {0x312921, 0x282421, 0x332a22, 0x312822, 0x352c23, 0x282420};
    for (int row = 0; row < 9; row++) {
        const int y = row * 92 - 24;
        rect(0, y, width, 90, wood[row % 6]);
        for (int j = y; j < y + 90; j += 2) {
            rect(0, j, width, 2, rnd(2) ? 0x20120702 : 0x12e0b37e);
            for (int k = 0; k < 13; k++) {
                const int a = 2 * rnd(width / 2), len = 2 * (2 + rnd(40));
                rect(a, j, len, 2, rnd(2) ? 0x260e0403 : 0x11ffd897);
            }
        }
        slope(0, y, width, 90, 0x2dedbe86, 0xaa150c09);
        for (int i = 0; i < 26; i++) {
            const int x = rnd(width), z = y + rnd(85), end = x + 2 + rnd(175), v = z + rnd(7) - 3;
            line(x, z, end, v, rnd(2) ? 0x600b0a08 : 0x16ddb986, 2);
        }
        for (int x : {58, 1216}) {
            oval(x, y + 43, 8, 6, 0x65080805);
            stud(x, y + 42, 4);
        }
    }
    for (int i = 0; i < 130; i++) {
        const int x = rnd(1300), y = rnd(height), u = x + rnd(54), v = y - rnd(40);
        line(x, y, u, v, 0x20a38c68, 1 + rnd(2));
    }
    for (auto [x, y, r] : {std::array{96, 114, 50}, std::array{107, 111, 49}, std::array{1022, 652, 42}})
        for (int i = 0; i < 130; i++) {
            const double a = unit() * 6.28;
            rect(x + int(std::round(std::cos(a) * r)), y + int(std::round(std::sin(a) * r * .85)), 3, 3,
                 0x28060709);
        }
    stain(1157, 534, 1.15, 71);

    // Vignette between offset circles (548,306,185) and (625,346,762).
    constexpr double dr = 577, dx = 77, dy = 40, div = dr * dr - dx * dx - dy * dy;
    for (int y = 0; y < height; ++y) {
        Color *row = data.data() + y * width;
        for (int x = 0; x < width; ++x) {
            const double u = x - 547.5, v = y - 305.5;
            const double d = u * u + v * v - 185 * 185, e = dx * u + dy * v + 185 * dr;
            const double t = d < 0 ? 0 : (std::sqrt(e * e + div * d) - e) / div;
            const unsigned opacity =
                t < .69 ? unsigned(22 + 90 * t / .69) : unsigned(112 + 94 * (t - .69) / .31);
            row[x] = over(over(row[x], t < .69 ? 0x0c0e0c : 0x0b0d0e, opacity), 0x0a1113, 52);
        }
    }

    seed = 4135;
    for (auto [x, w] : {std::array{144, 516}, std::array{676, 460}}) {
        // Each shadow ring is painted once, including the interior beneath the tabs.
        rect(x + 2, 125, w + 2, 483, 0x83000302);
        for (int i = 2; i <= 15; i++) {
            const unsigned opacity = unsigned(255 * (1 - std::pow(1 - 12. / 255, 16 - i)));
            edge(x - i + 3, 126 - i, w + i * 2, 481 + i * 2, (opacity << 24) | 0x000302);
        }
        rect(x, 122, w, 56, 0x191c1a);
        slope(x, 122, w, 56, 0x45433a, 0x111210, 1);
        rect(x, 175, w, 3, 0x35352e);
    }
    bevel(144, 188, 516, 410, 0x343733);
    cloth(149, 193, 506, 400, 0x363936);
    edge(149, 193, 506, 400, 0x23251f);
    slope(154, 209, 50, 368, 0x171813, 0x696450);
    rect(156, 211, 46, 364, 0x202220);
    grid(214, 213, 12, 10, 0x31302a, 0x57554a);
    for (int x : {151, 652})
        for (int y : {195, 590})
            stud(x, y);
    for (int x : {222, 613})
        for (int y : {198, 585}) {
            rect(x, y, 25, 2, 0x262924);
            rect(x + 2, y + 2, 22, 1, 0x5b5d4c);
        }
    grain();
}

void Pixels::backpack() {
    auto strapClasp = [&](int x, int y) {
        rect(x - 13, y - 10, 27, 23, 0x161a16);
        rect(x - 11, y - 9, 23, 19, 0x7c7865);
        rect(x - 9, y - 7, 19, 15, 0x242921);
        rect(x - 11, y - 9, 22, 2, 0xa39a80);
        rect(x - 9, y + 8, 18, 2, 0x4c4838);
        rect(x - 6, y - 5, 13, 11, 0x34372a);
        rect(x - 6, y, 13, 2, 0x817860);
        rect(x - 4, y + 1, 7, 3, 0xaaa188);
    };
    auto webbing = [&](int x, int y, int w, int h) {
        rect(x, y, w, h, 0x171a14);
        rect(x + 2, y, w - 4, h, 0x4a4935);
        for (int i = 3; i < w - 2; i += 5)
            rect(x + i, y, 2, h, 0x4010120e);
        line(x + 2, y, x + 2, y + h - 1, 0x79765c);
        rect(x + w - 4, y, 2, h, 0x252820);
    };

    bevel(676, 188, 460, 410, 0x2c2c21);
    cloth(681, 193, 450, 400, 0x3d3f31);
    stitches(685, 197, 442, 392, 0x61a39768);
    // Padded side seams surround the actual 9 x 6 compartment.
    cloth(730, 272, 352, 242, 0x464635);
    slope(730, 272, 352, 242, 0x706d55, 0x22231c);
    stitches(734, 276, 344, 234, 0x61a39768);
    for (int x : {691, 1089}) {
        cloth(x, 237, 32, 304, 0x33352a);
        slope(x, 237, 32, 304, 0x1c201b, 0x5a5941);
        webbing(x + 3, 193, 26, 399);
        for (int y : {284, 326, 368, 410, 452, 494}) {
            rect(x, y, 32, 18, 0x1a1a13);
            cloth(x, y, 32, 15, 0x55533b);
            slope(x, y, 32, 15, 0x65644c, 0x2c2c23, 1);
            for (int j = 3; j < 31; j += 6)
                rect(x + j, y + 3, 3, 1, 0x87815a);
        }
    }
    cloth(688, 202, 436, 60, 0x4c4a38);
    slope(688, 202, 436, 60, 0x71694d, 0x22211b);
    stitches(694, 207, 424, 50, 0x83938357);
    rect(690, 262, 432, 4, 0x24211b);
    for (int i = 0; i < 6; ++i)
        rect(690, 266 + i, 432, 1, Color(108 - 19 * i) << 24);
    rect(780, 215, 252, 34, 0x2f3026);
    stitches(783, 218, 246, 28, 0x72968561);
    speck(784, 218, 234, 26, 40);
    for (int x : {694, 1092}) {
        webbing(x, 192, 26, 80);
        strapClasp(x + 13, 233);
    }
    cloth(688, 524, 436, 60, 0x363729);
    edge(688, 524, 436, 60, 0x23261f, 2);
    stitches(692, 528, 428, 52, 0x79948663);
    rect(690, 526, 432, 2, 0x777054);
    rect(690, 547, 432, 13, 0x191c16);
    for (int i = 0; i < 71; i++) {
        rect(692 + i * 6, 549, 3, 4, 0x746b50);
        rect(695 + i * 6, 553, 3, 4, 0x605b46);
    }
    rect(794, 545, 18, 16, 0x151712);
    slope(796, 547, 14, 12, 0xa39369, 0x5e5842, 3);
    line(798, 553, 779, 564, 0x181a16, 5);
    line(799, 554, 781, 564, 0xa58e5b, 2);
    rect(776, 562, 8, 8, 0x736a4a);
    for (int x : {694, 1092}) {
        webbing(x, 516, 26, 78);
        rect(x, 550, 26, 3, 0x1f2118);
        rect(x + 1, 553, 24, 2, 0x72694e);
    }
    stain(1030, 562, .66, 143);
}
void Pixels::warehouse() {

    bevel(676, 188, 460, 410, 0x44443b);
    cloth(681, 193, 450, 400, 0x3d413d);
    for (int x : {683, 1128})
        for (int y : {195, 590})
            stud(x, y);
    for (int y : {201, 566}) {
        rect(691, y, 430, 19, 0x272b28);
        slope(691, y, 430, 19, 0x1f221f, 0x55594c, 1);
        for (int x : {706, 1028})
            for (int i = 0; i < 12; i++)
                rect(x + 7 * i, y + 4, 4, 11, 0x505347);
        rect(871, y + 7, 70, 5, 0x191e1d);
        rect(873, y + 11, 66, 1, 0x4b4b42);
    }
}
void Pixels::portrait(bool masked) {
    seed = 419 + int(masked);
    constexpr Color dark = 0x151718;
    if (!masked) {
        // Faded cap and beard.

        polygon({0, 44, 0,  38, 5,  33, 13, 30, 10, 23, 7,  21, 7,  13, 10, 6,  16, 2,  26, 2,  32,
                 5, 34, 13, 42, 16, 42, 18, 35, 19, 34, 24, 37, 28, 34, 30, 34, 34, 42, 39, 44, 44},
                dark);
        polygon({1, 44, 2, 38, 12, 31, 29, 30, 42, 40, 43, 44}, 0x3f4637);
        polygon({2, 44, 3, 38, 13, 31, 16, 34, 9, 40, 9, 44}, 0x77775a);
        line(4, 38, 12, 33, 0xb0a472);
        polygon({8, 36, 7, 30, 11, 28, 18, 30, 31, 33, 38, 42, 31, 44, 20, 40}, 0x643425);
        polygon({9, 31, 16, 31, 23, 37, 33, 39, 35, 42, 24, 40, 14, 36}, 0xa45b35);
        rect(12, 32, 5, 1, 0xc27a4b);
        polygon({12, 13, 31, 13, 34, 20, 33, 23, 36, 27, 32, 28, 32, 33, 27, 37, 20, 35, 13, 28, 10, 22},
                0x854e36);
        polygon({21, 15, 32, 17, 33, 21, 31, 22, 34, 27, 30, 28, 23, 28, 20, 25}, 0xbe8055);
        polygon({29, 22, 31, 22, 32, 25, 34, 26, 34, 27, 31, 27, 29, 25}, 0xe0a773);
        rect(23, 23, 5, 2, 0xde9b65);
        rect(21, 22, 3, 2, 0xd18d5d);
        rect(25, 20, 6, 2, 0x48291d);
        rect(27, 22, 4, 1, dark);
        rect(27, 22, 2, 1, 0xffdb94);
        rect(29, 21, 1, 2, dark);
        rect(32, 20, 2, 2, 0x492b22);
        rect(30, 27, 4, 1, 0x613726);
        rect(24, 26, 3, 1, 0x8b5336);
        polygon({10, 16, 21, 17, 20, 26, 22, 28, 26, 29, 30, 28, 34,
                 29, 33, 35, 31, 38, 23, 37, 17, 32, 14, 27, 11, 26},
                0x413a31);
        polygon({17, 24, 20, 27, 23, 30, 28, 29, 32, 31, 33, 35, 30, 38, 23, 36, 18, 32}, 0x796854);
        rect(24, 30, 7, 2, 0xa59772);
        rect(27, 32, 6, 1, dark);
        rect(27, 34, 4, 1, 0xc1ac81);
        rect(22, 32, 2, 2, 0xa49472);
        rect(19, 29, 2, 3, 0xa19070);
        rect(13, 22, 4, 5, 0xb27650);
        rect(13, 23, 2, 2, 0x7c4935);
        rect(17, 19, 2, 6, 0x73634f);
        polygon({8, 16, 11, 7, 17, 3, 26, 3, 31, 6, 33, 14, 21, 17, 12, 18}, 0x605a43);
        polygon({12, 8, 18, 4, 25, 4, 21, 8, 19, 13, 10, 14}, 0x8d805b);
        line(13, 8, 18, 5, 0xbba476);
        rect(21, 4, 4, 1, 0xbda577);
        rect(24, 7, 2, 6, 0x726b52);
        rect(26, 8, 5, 4, 0x484836);
        rect(27, 9, 3, 2, 0xad9766);
        polygon({8, 15, 30, 13, 41, 16, 40, 18, 27, 18, 17, 17, 9, 19}, 0x2f3228);
        line(21, 15, 34, 14, 0x918462);
        line(33, 14, 40, 16, 0xb5a773);
        rect(20, 16, 15, 1, 0x645e44);
        rect(12, 37, 3, 7, 0x292823);
        rect(16, 38, 1, 6, 0xaaa176);
    } else {
        polygon(
            {0, 44, 2, 38, 7, 32, 5, 25, 8, 14, 15, 5, 23, 2, 32, 5, 37, 14, 39, 23, 37, 32, 44, 38, 44, 44},
            0x0c1012);
        polygon(
            {1, 44, 4, 38, 10, 32, 6, 25, 9, 15, 16, 6, 23, 3, 31, 6, 36, 14, 38, 23, 35, 34, 42, 38, 44, 44},
            0x343b3d);
        polygon({8, 26, 10, 15, 16, 7, 23, 4, 31, 6, 35, 14, 30, 12, 25, 12, 15, 21, 12, 30}, 0x55605f);
        line(10, 16, 17, 7, 0x78827b);
        line(17, 7, 23, 4, 0x9a9681);
        line(25, 5, 30, 6, 0xa18c77);
        line(9, 20, 10, 15, 0x737d76);
        polygon({13, 25, 18, 18, 26, 12, 32, 13, 36, 20, 34, 31, 29, 38, 22, 38, 16, 32}, 0x111415);
        polygon({18, 20, 27, 14, 32, 15, 34, 20, 24, 19, 17, 23}, 0x242423);
        polygon({19, 22, 25, 21, 28, 22, 33, 21, 34, 24, 26, 26, 20, 25}, 0x83513a);
        rect(21, 22, 4, 1, 0xdfaa6c);
        rect(23, 22, 1, 2, 0x352422);
        rect(30, 22, 2, 1, 0xffc574);
        rect(27, 23, 2, 2, 0xc68755);
        polygon({17, 24, 26, 26, 35, 24, 34, 33, 28, 38, 22, 35, 19, 31}, 0x282725);
        line(23, 27, 31, 26, 0x514739);
        line(21, 29, 30, 28, 0x4d4336);
        line(26, 32, 33, 30, 0x554333);
        line(25, 34, 30, 33, 0x181817);
        polygon({11, 30, 19, 35, 28, 38, 36, 32, 37, 37, 32, 43, 24, 44, 16, 39}, 0x723a30);
        line(18, 36, 27, 39, 0xb05b40);
        line(27, 40, 35, 36, 0x9b4a33);
        line(3, 40, 12, 33, 0x73736b);
        line(8, 41, 12, 37, 0x4b534f, 2);
        rect(17, 41, 3, 2, 0xa58960);
    }

    grain(12);
}

// Masks use the v5 sidebar's 14-column design grid. Storage, gear and
// ammunition are intentionally different silhouettes even without colour.
constexpr std::uint16_t glyphs[][14] = {
    // grid
    {0x3f3f, 0x3f3f, 0x3f3f, 0x3f3f, 0x3f3f, 0x3f3f, 0x0000, 0x0000, 0x3f3f, 0x3f3f, 0x3f3f, 0x3f3f, 0x3f3f,
     0x3f3f},
    // med
    {0x01e0, 0x01e0, 0x01e0, 0x01e0, 0x01e0, 0x3fff, 0x3fff, 0x3fff, 0x3fff, 0x01e0, 0x01e0, 0x01e0, 0x01e0,
     0x01e0},
    // tools
    {0x003c, 0x0070, 0x00e0, 0x00e1, 0x00f3, 0x00ff, 0x01fe, 0x03cc, 0x0780, 0x0f00, 0x1e00, 0x3600, 0x3c00,
     0x1800},
    // ammo
    {0x1084, 0x39ce, 0x39ce, 0x39ce, 0x0000, 0x39ce, 0x39ce, 0x39ce, 0x39ce, 0x39ce, 0x39ce, 0x0000, 0x39ce},
    // gear
    {0x0618, 0x0e1c, 0x0c0c, 0x0c0c, 0x1dee, 0x3807, 0x37fb, 0x3003, 0x36db, 0x36db, 0x36db, 0x3003, 0x1ffe},
    // parts
    {0x01e0, 0x01e0, 0x1bf6, 0x1ffe, 0x0f3c, 0x3c0f, 0x3807, 0x3807, 0x3c0f, 0x0f3c, 0x1ffe, 0x1bf6, 0x01e0,
     0x01e0},
    // pack
    {0x03f0, 0x0210, 0x0ffc, 0x1806, 0x1bf6, 0x1806, 0x3807, 0x3bf7, 0x3a17, 0x3a17, 0x3a17, 0x1bf6, 0x1806,
     0x0ffc},
    // store
    {0x00c0, 0x03f0, 0x0f3c, 0x3c0f, 0x3003, 0x37fb, 0x340b, 0x37fb, 0x3003, 0x37fb, 0x340b, 0x37fb, 0x3003,
     0x3fff},
};
constexpr int iconSize = 24;
constexpr int iconCount = static_cast<int>(UiMerchantGlyph::Close) + 1;

Texture makeGlyphs(SDL_Renderer *renderer) {
    Pixels atlas(iconCount * iconSize, iconSize);
    constexpr Color white = 0xffffff;
    for (int i = 0; i < 8; ++i) {
        const int height = glyphs[i][13] ? 14 : 13;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < 14; ++x) {
                if (glyphs[i][y] & (0x2000 >> x)) {
                    const int left = i * iconSize + int(std::round(12 + (x - 7) * 1.5));
                    const int top = int(std::round(12 + (y - height * .5) * 1.5));
                    atlas.rect(left, top, 2, 2, white);
                }
            }
    }
    const int cash = static_cast<int>(UiMerchantGlyph::Cash) * iconSize;
    atlas.edge(cash + 2, 6, 21, 12, white, 2);
    atlas.rect(cash, 20, 20, 2, white);
    atlas.rect(cash + 5, 11, 2, 3, white);
    atlas.rect(cash + 18, 11, 2, 3, white);
    atlas.rect(cash + 9, 9, 6, 6, white);
    const int close = static_cast<int>(UiMerchantGlyph::Close) * iconSize;
    for (int i = 0; i < 9; ++i) {
        const int step = (3 * i + 1) / 2;
        atlas.rect(close + 5 + step, 5 + step, 3, 3, white);
        atlas.rect(close + 5 + step, 17 - step, 3, 3, white);
    }
    return atlas.upload(renderer);
}

constexpr SDL_FRect screen{0, 0, 1280, 720};
constexpr SDL_FRect panel{676, 188, 464, 417}; // includes lower and right drop shadow
} // namespace

struct UiMerchantPaint::State {
    SDL_Renderer *renderer{};
    Texture base, icons;
    std::array<Texture, 2> faces;
    struct Pane {
        Texture texture;
        int cols{}, rows{};
    };
    std::array<Pane, 2> panes;
};

UiMerchantPaint::UiMerchantPaint() = default;
UiMerchantPaint::~UiMerchantPaint() = default;

bool UiMerchantPaint::init(SDL_Renderer *renderer) {
    reset();
    if (!renderer)
        return false;
    auto s = std::make_unique<State>();
    s->renderer = renderer;
    Pixels base(1280, 720);
    base.counter();
    s->base = base.upload(renderer);
    s->icons = makeGlyphs(renderer);
    if (!s->base.valid() || !s->icons.valid())
        return false;
    for (int i = 0; i < 2; i++) {
        Pixels face(44, 44);
        face.portrait(i != 0);
        s->faces[i] = face.upload(renderer);
        if (!s->faces[i].valid())
            return false;
    }
    state_ = std::move(s);
    return true;
}
void UiMerchantPaint::reset() {
    state_.reset();
}

bool UiMerchantPaint::background(bool stash, int cols, int rows) {
    if (!state_ || cols < 0 || rows < 0 || cols > 12 || rows > 10)
        return false;
    auto &s = *state_;
    auto &pane = s.panes[stash ? 1 : 0];
    if (!pane.texture.valid() || pane.cols != cols || pane.rows != rows) {
        Pixels side(int(panel.w), int(panel.h), int(panel.x), int(panel.y));
        side.seed = stash ? 544 : 543;
        if (stash)
            side.warehouse();
        else
            side.backpack();
        side.grid(906 - cell * cols / 2, 393 - cell * rows / 2, cols, rows, stash ? 0x303431 : 0x343229,
                  stash ? 0x555c54 : 0x605c4e);
        side.grain();
        pane.texture = side.upload(s.renderer);
        if (!pane.texture.valid())
            return false;
        pane.cols = cols;
        pane.rows = rows;
    }
    return SDL_RenderTexture(s.renderer, s.base.get(), nullptr, &screen) &&
           SDL_RenderTexture(s.renderer, pane.texture.get(), nullptr, &panel);
}

void UiMerchantPaint::portrait(bool blackMarket, int x, int y) {
    if (!state_)
        return;
    const SDL_FRect area{float(x), float(y), 44, 44};
    SDL_RenderTexture(state_->renderer, state_->faces[blackMarket ? 1 : 0].get(), nullptr, &area);
}

void UiMerchantPaint::glyph(UiMerchantGlyph kind, int cx, int cy, SDL_Color color) {
    const int i = static_cast<int>(kind);
    if (!state_ || i < 0 || i >= iconCount)
        return;
    const SDL_FRect src{float(i * iconSize), 0, iconSize, iconSize};
    const SDL_FRect dst{float(cx - iconSize / 2), float(cy - iconSize / 2), iconSize, iconSize};
    auto *atlas = state_->icons.get();
    SDL_SetTextureColorMod(atlas, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(atlas, color.a);
    SDL_RenderTexture(state_->renderer, atlas, &src, &dst);
}
