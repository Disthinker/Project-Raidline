#include "ui_deployment_paint.h"
#include "ui_pixel_font.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>

namespace {
constexpr SDL_Color rgb(unsigned value, Uint8 alpha = 255) {
    return {static_cast<Uint8>(value >> 16), static_cast<Uint8>(value >> 8), static_cast<Uint8>(value),
            alpha};
}

constexpr auto coal = rgb(0x111417);

// Round the two edges independently so adjoining blocks on a 16-pixel glyph
// share their boundary even when scaled to a non-integer multiple.
class Brush {
  public:
    explicit Brush(SDL_Renderer *renderer, float x = 0, float y = 0, float scale = 1)
        : renderer_(renderer), x_(x), y_(y), scale_(scale) {
        SDL_GetRenderDrawColorFloat(renderer_, &old_.r, &old_.g, &old_.b, &old_.a);
        SDL_GetRenderScale(renderer_, &sx_, &sy_);
        SDL_FRect output{};
        int w{}, h{};
        SDL_RendererLogicalPresentation presentation{};
        if (SDL_GetRenderLogicalPresentation(renderer_, &w, &h, &presentation) &&
            presentation != SDL_LOGICAL_PRESENTATION_DISABLED && w > 0 && h > 0 &&
            SDL_GetRenderLogicalPresentationRect(renderer_, &output)) {
            sx_ *= output.w / w;
            sy_ *= output.h / h;
        }
        SDL_GetRenderDrawBlendMode(renderer_, &mode_);
        if (mode_ != SDL_BLENDMODE_BLEND)
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    }
    ~Brush() {
        SDL_SetRenderDrawColorFloat(renderer_, old_.r, old_.g, old_.b, old_.a);
        if (mode_ != SDL_BLENDMODE_BLEND)
            SDL_SetRenderDrawBlendMode(renderer_, mode_);
    }

    void fill(SDL_FRect box, SDL_Color c) const {
        if (box.w <= 0 || box.h <= 0 || !c.a)
            return;
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
        // The software renderer truncates origin and size separately. Share
        // pixel edges at fractional logical scales (notably 720p -> 1080p).
        const auto snap = [](float &start, float &length, float s) {
            if (s <= 0 || s == 1)
                return;
            const float low = std::round(start * s), high = std::round((start + length) * s);
            start = (low + .001f) / s;
            length = (std::max(1.f, high - low) + .001f) / s;
        };
        snap(box.x, box.w, sx_);
        snap(box.y, box.h, sy_);
        SDL_RenderFillRect(renderer_, &box);
    }
    void rect(int x, int y, int w, int h, SDL_Color c) const {
        const float left = std::round(x_ + x * scale_);
        const float top = std::round(y_ + y * scale_);
        fill({left, top, std::round(x_ + (x + w) * scale_) - left, std::round(y_ + (y + h) * scale_) - top},
             c);
    }
    void line(int x, int y, int x2, int y2, SDL_Color c, int thickness = 1) const {
        const int dx = x2 - x, dy = y2 - y;
        const int n = std::max({1, std::abs(dx), std::abs(dy)});
        for (int i = 0; i <= n; ++i)
            rect(x + static_cast<int>(std::lround(double(dx * i) / n)),
                 y + static_cast<int>(std::lround(double(dy * i) / n)), thickness, thickness, c);
    }
    void disk(int x, int y, int r, SDL_Color c) const {
        for (int j = -r; j <= r; ++j) {
            const int half = static_cast<int>(std::lround(std::sqrt(r * r - j * j)));
            rect(x - half, y + j, half * 2 + 1, 1, c);
        }
    }
    void outline(SDL_FRect box, float width, SDL_Color c) const {
        if (width * 2 >= std::min(box.w, box.h)) {
            fill(box, c);
            return;
        }
        fill({box.x, box.y, box.w, width}, c);
        fill({box.x, box.y + box.h - width, box.w, width}, c);
        fill({box.x, box.y + width, width, box.h - 2 * width}, c);
        fill({box.x + box.w - width, box.y + width, width, box.h - 2 * width}, c);
    }

  private:
    SDL_Renderer *renderer_;
    float x_, y_, scale_;
    float sx_{1.f}, sy_{1.f};
    SDL_FColor old_{};
    SDL_BlendMode mode_{};
};

void arrow(const Brush &b, bool left, SDL_Color c) {
    b.rect(0, 3, 10, 1, c);
    for (int i = -3; i <= 3; ++i)
        b.rect(left ? std::abs(i) : 8 - std::abs(i), 3 + i, 2, 1, c);
}

// A torn brush stroke stays fixed when a button receives focus. Local noise
// has no relationship to the world seed or frame time.
void daub(const Brush &b, int w, int h, bool hover, bool enabled) {
    const auto base = rgb(!enabled ? 0x433e35 : hover ? 0xbc4d34 : 0x923323);
    const auto rim = rgb(!enabled ? 0x5a5348 : hover ? 0xd76b44 : 0xb3432e);
    std::uint32_t seed = 117;
    const auto roll = [&seed](int count) {
        seed = seed * 1664525U + 1013904223U;
        return static_cast<int>((seed >> 8) % static_cast<unsigned>(count));
    };
    for (int y = 0; y < h; y += 3) {
        const int inset = roll(8);
        b.rect(inset, y, w - inset - roll(9), std::min(3, h - y), roll(4) ? base : rim);
    }
    b.rect(7, 6, w - 14, h - 12, base);
    for (int i = 0; i < 70; ++i) {
        const int x = roll(w - 10), y = roll(h - 2);
        b.rect(x, y, 2 + i % 9, 1 + i % 2, i % 2 ? rgb(0xfe8d54, 34) : rgb(0x3d231d, 54));
    }
    for (int i = 0; i < 12; ++i) {
        const int y = roll(h - 2);
        b.rect(0, y, 3 + roll(14), 2, rim);
        b.rect(w - 3 - roll(6), y, 3, 2, rim);
    }
}
} // namespace

struct UiDeploymentPaint::State {
    SDL_Renderer *renderer{};
    UiPixelFont font;
    struct Label {
        Texture mask;
        std::uint64_t usage{};
    };
    std::map<std::string, Label, std::less<>> labels;
    std::uint64_t sequence{};

    SDL_Texture *mask(std::string_view text) {
        auto found = labels.find(text);
        if (found == labels.end()) {
            // A single mask serves all tints and sizes. Dynamic quantities and
            // time labels must not keep growing the cache across deployments.
            constexpr std::size_t limit = 128;
            if (font.width(text) > 4096)
                return nullptr;
            auto image = font.rasterize(renderer, text, rgb(0xffffff));
            if (!image.valid())
                return nullptr;
            if (labels.size() >= limit)
                labels.erase(std::min_element(labels.begin(), labels.end(), [](const auto &a, const auto &b) {
                    return a.second.usage < b.second.usage;
                }));
            found = labels.emplace(std::string(text), Label{std::move(image), 0}).first;
        }
        found->second.usage = ++sequence;
        return found->second.mask.get();
    }
};

UiDeploymentPaint::UiDeploymentPaint() = default;
UiDeploymentPaint::~UiDeploymentPaint() = default;

bool UiDeploymentPaint::init(SDL_Renderer *renderer, const std::filesystem::path &assetsRoot) {
    reset();
    if (!renderer)
        return false;
    auto state = std::make_unique<State>();
    if (!state->font.load(assetsRoot / UiPixelFont::asset))
        return false;
    state->renderer = renderer;
    state_ = std::move(state);
    return true;
}

void UiDeploymentPaint::reset() {
    state_.reset();
}

void UiDeploymentPaint::text(SDL_FRect box, std::string_view value, int size, SDL_Color color,
                             UiTextAlign align) {
    if (!state_ || value.empty() || value.size() > 4096 || size <= 0 || color.a == 0 || box.w < 1 ||
        box.h < 1)
        return;
    auto *texture = state_->mask(value);
    if (!texture)
        return;
    float width{}, height{};
    if (!SDL_GetTextureSize(texture, &width, &height) || width <= 0 || height <= 0)
        return;
    // Fusion Pixel's 12px strike includes transparent vertical padding.
    const float scale = std::min({size / 12.0f, box.h / 12.0f, box.w / width});
    const float w = std::round(width * scale), h = std::round(height * scale);
    const float alignFactor = align == UiTextAlign::Left ? 0.f : align == UiTextAlign::Right ? 1.f : .5f;
    const SDL_FRect dst{std::round(box.x + (box.w - w) * alignFactor), std::round(box.y + (box.h - h) * .5f),
                        w, h};
    SDL_SetTextureColorMod(texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(texture, color.a);
    SDL_RenderTexture(state_->renderer, texture, nullptr, &dst);
}

void UiDeploymentPaint::fill(SDL_FRect box, SDL_Color color) {
    if (state_)
        Brush(state_->renderer).fill(box, color);
}

void UiDeploymentPaint::edge(SDL_FRect box, SDL_Color color, int width) {
    if (state_ && width > 0)
        Brush(state_->renderer).outline(box, static_cast<float>(width), color);
}

void UiDeploymentPaint::back(int x, int y, SDL_Color color) {
    if (!state_)
        return;
    arrow(Brush(state_->renderer, x - 20.f, y - 14.f, 4), true, color);
}

void UiDeploymentPaint::button(SDL_FRect box, std::string_view value, bool highlighted, bool enabled) {
    if (!state_ || box.w < 16 || box.h < 14)
        return;
    const Brush b(state_->renderer, box.x, box.y);
    daub(b, static_cast<int>(box.w), static_cast<int>(box.h), highlighted, enabled);
    const bool hasArrow = box.w >= 125 && box.h >= 32;
    const float gutter = hasArrow ? 60.f : 0.f;
    text({box.x + 12, box.y, box.w - 24 - gutter, box.h}, value,
         std::count_if(value.begin(), value.end(), [](unsigned char c) { return (c & 0xc0u) != 0x80u; }) >= 4
             ? 27
             : 30,
         rgb(enabled ? 0xfff2d8 : 0xb9ac96), UiTextAlign::Center);
    if (hasArrow)
        arrow(Brush(state_->renderer, box.x + box.w - 63, box.y + box.h * .5f - 10, 3), false,
              rgb(enabled ? 0xffe6c6 : 0xa19583));
}

void UiDeploymentPaint::tick(int cx, int cy, bool yes, bool hover) {
    if (!state_)
        return;
    const Brush b(state_->renderer, cx - 17.f, cy - 17.f);
    const auto stroke = rgb(yes ? 0xc6d79b : hover ? 0xf6e1b7 : 0x8b816a);
    b.rect(0, 0, 34, 34, rgb(yes ? 0x404a31 : 0x211f1c));
    b.outline({cx - 17.f, cy - 17.f, 34, 34}, 2.f, stroke);
    if (yes) {
        b.line(7, 16, 13, 22, stroke, 4);
        b.line(13, 22, 24, 10, stroke, 4);
    }
}

void UiDeploymentPaint::slash(int x, int y, int count) {
    if (!state_)
        return;
    const Brush b(state_->renderer, static_cast<float>(x), static_cast<float>(y));
    const auto active = rgb(count == 1 ? 0xaac68c : count == 2 ? 0xe0a75e : 0xee6548);
    for (int j = 0; j < 3; ++j) {
        const auto color = j < count ? active : rgb(0x554d42);
        for (int i = 0; i < 14; ++i)
            b.rect(j * 17 + 14 - i, 2 * i - 14, i < 3 ? 4 : i > 11 ? 3 : 8, 2, color);
        b.rect(j * 17 + 14, -17, 3, 5, color);
        b.rect(j * 17 + 1, 12, 2, 3, color);
    }
}

void UiDeploymentPaint::glyph(std::string_view kind, int cx, int cy, int size, SDL_Color color) {
    if (!state_ || size <= 0)
        return;
    if (kind == "next") {
        arrow(Brush(state_->renderer, cx - size * .5f, cy - size * .35f, size * .1f), false, color);
        return;
    }
    const Brush b(state_->renderer, cx - size * .5f, cy - size * .5f, size / 16.f);
    const auto mark = [&](int x, int y, int w, int h) { b.rect(x, y, w, h, color); };
    const auto cut = [&](int x, int y, int w, int h) { b.rect(x, y, w, h, coal); };
    if (kind == "maps" || kind == "terrain") {
        for (int i = 0; i < 16; ++i) {
            const int fold = (i < 5 ? 5 - i : i < 10 ? i - 5 : 15 - i);
            mark(i, 1 + (fold + 1) / 2, 1, 11);
        }
        cut(4, 3, 1, 9);
        cut(10, 4, 1, 9);
        cut(6, 5, 3, 3);
        cut(7, 8, 1, 2);
    } else if (kind == "clock") {
        b.disk(7, 7, 7, color);
        b.disk(7, 7, 5, coal);
        mark(7, 3, 1, 5);
        b.line(7, 7, 10, 9, color);
    } else if (kind == "can") {
        mark(1, 3, 3, 2);
        mark(4, 1, 9, 3);
        cut(6, 2, 5, 1);
        mark(2, 5, 12, 9);
        mark(4, 14, 9, 1);
        cut(4, 6, 8, 7);
        b.line(4, 6, 11, 12, color);
        b.line(4, 12, 11, 6, color);
        mark(6, 8, 4, 3);
    } else if (kind == "permit") {
        mark(0, 3, 16, 11);
        cut(2, 4, 12, 8);
        mark(3, 5, 4, 4);
        mark(3, 10, 5, 1);
        mark(9, 6, 4, 1);
        mark(9, 9, 3, 1);
        mark(5, 1, 6, 3);
        cut(6, 2, 4, 1);
    } else if (kind == "check") {
        mark(1, 2, 13, 13);
        cut(3, 4, 9, 9);
        mark(5, 0, 5, 5);
        cut(6, 1, 3, 1);
        for (int y : {6, 9, 12})
            mark(4, y, 6, 1);
    } else if (kind == "warn") {
        for (int i = 0; i < 8; ++i)
            mark(7 - i, 2 * i, 2 + 2 * i, 2);
        cut(7, 4, 2, 5);
        cut(7, 11, 2, 2);
    } else if (kind == "people") {
        mark(5, 1, 5, 6);
        mark(3, 8, 9, 2);
        mark(2, 10, 11, 4);
        mark(11, 3, 3, 4);
        mark(13, 8, 2, 5);
        mark(1, 3, 3, 4);
        mark(0, 8, 2, 5);
    } else if (kind == "case") {
        mark(4, 1, 8, 3);
        cut(6, 2, 4, 2);
        mark(1, 4, 14, 10);
        cut(1, 8, 14, 1);
        mark(6, 7, 4, 4);
        cut(7, 8, 2, 2);
    } else if (kind == "route") {
        mark(0, 9, 5, 5);
        cut(1, 10, 3, 3);
        mark(10, 0, 5, 5);
        cut(11, 1, 3, 3);
        mark(1, 3, 2, 5);
        mark(3, 3, 4, 2);
        mark(6, 5, 2, 7);
        mark(8, 10, 6, 2);
        mark(12, 6, 2, 5);
    } else if (kind == "sun") {
        b.disk(7, 7, 4, color);
        for (int i : {-1, 1}) {
            mark(7 + i * 6, 6, 1, 3);
            mark(6, 7 + i * 6, 3, 1);
            for (int j : {-1, 1})
                mark(6 + i * 5, 6 + j * 5, 2, 2);
        }
    } else if (kind == "bag") {
        mark(5, 0, 6, 4);
        cut(7, 1, 2, 3);
        mark(3, 2, 10, 11);
        mark(1, 6, 14, 7);
        cut(3, 5, 10, 1);
        cut(4, 8, 8, 6);
        mark(5, 9, 6, 4);
        cut(5, 10, 6, 1);
    } else if (kind == "cancel") {
        b.line(3, 3, 12, 12, color, 2);
        b.line(3, 12, 12, 3, color, 2);
    } else if (kind == "file") {
        mark(2, 1, 5, 3);
        mark(1, 3, 13, 10);
        cut(3, 5, 9, 7);
        mark(4, 7, 6, 1);
        mark(4, 9, 5, 1);
    } else if (kind == "pin") {
        b.disk(7, 5, 5, color);
        for (int i = 0; i < 5; ++i)
            mark(3 + i, 6 + 2 * i, 9 - 2 * i, 2);
        b.disk(7, 5, 2, coal);
    }
}

void UiDeploymentPaint::landmark(int index, int cx, int cy, SDL_Color color) {
    if (!state_)
        return;
    const Brush b(state_->renderer, cx - 24.f, cy - 19.f, 2);
    const auto mark = [&](int x, int y, int w, int h) { b.rect(x, y, w, h, color); };
    switch (index) {
    case 0: // Depot
        for (int i = 0; i <= 6; ++i)
            mark(12 - (11 * i + 3) / 6, 2 + i, 1 + 2 * ((11 * i + 3) / 6), 1);
        mark(3, 8, 19, 10);
        b.line(3, 9, 12, 4, coal);
        b.line(12, 4, 21, 9, coal);
        b.rect(6, 10, 12, 9, coal);
        for (int y : {11, 13, 15})
            mark(7, y, 10, 1);
        mark(18, 2, 2, 4);
        break;
    case 1: // Bridge
        for (int x : {5, 17}) {
            mark(x, 3, 2, 14);
            mark(x - 1, 2, 4, 2);
            mark(x - 1, 15, 4, 2);
        }
        mark(0, 12, 24, 2);
        b.line(0, 9, 5, 4, color);
        b.line(5, 4, 10, 8, color);
        b.line(18, 4, 13, 8, color);
        mark(10, 8, 4, 1);
        b.line(18, 4, 23, 9, color);
        for (int x = 2; x < 23; x += 3)
            mark(x, 8, 1, 4);
        break;
    case 2: // Works
        mark(2, 10, 20, 8);
        for (int x : {2, 8, 14}) {
            for (int i = 0; i < 5; ++i)
                mark(x + 5 - i, 6 + i, 1 + i, 1);
            b.rect(x + 1, 13, 4, 2, coal);
        }
        mark(18, 2, 3, 11);
        mark(17, 1, 5, 2);
        b.rect(18, 4, 3, 1, coal);
        mark(11, 4, 3, 6);
        break;
    case 3: // Exchange
        mark(2, 4, 20, 2);
        mark(4, 6, 16, 6);
        mark(2, 11, 20, 2);
        for (int x : {5, 10, 15})
            b.rect(x, 7, 4, 3, coal);
        mark(5, 13, 2, 6);
        mark(17, 13, 2, 6);
        b.line(6, 13, 17, 18, color);
        b.line(6, 18, 17, 13, color);
        mark(8, 0, 1, 4);
        mark(9, 0, 5, 2);
        mark(17, 2, 1, 2);
        break;
    case 4: // Hospital
        mark(5, 2, 14, 16);
        mark(1, 9, 22, 9);
        b.rect(11, 4, 2, 7, coal);
        b.rect(9, 6, 6, 2, coal);
        b.rect(10, 13, 4, 5, coal);
        for (int x : {2, 6, 15, 19}) {
            b.rect(x, 11, 3, 2, coal);
            b.rect(x, 15, 3, 2, coal);
        }
        break;
    default:
        glyph("pin", cx, cy, 36, color);
        return;
    }
    mark(0, 18, 24, 1);
}

void UiDeploymentPaint::document(int index, int cx, int cy) {
    if (!state_)
        return;
    const Brush b(state_->renderer, cx - 36.f, cy - 36.f, 3.f);
    constexpr auto k = rgb(0x191b18), shade = rgb(0x655444), face = rgb(0xd4bb87);
    constexpr auto rust = rgb(0xaa482e), cream = rgb(0xeed8a6), ink = rgb(0x594c38);
    switch (index) {
    case 0: // Folded transit map
        for (int x = 0; x < 24; ++x) {
            const int y = 2 + (x < 8 ? 7 - x : x < 16 ? x - 7 : 23 - x) / 3;
            b.rect(x, y, 1, 18, k);
            if (x > 0 && x < 23)
                b.rect(x, y + 1, 1, 16, x < 8 || x > 15 ? face : rgb(0x97815d));
        }
        b.rect(7, 4, 1, 15, cream);
        b.rect(15, 6, 1, 15, shade);
        for (int y : {8, 14}) {
            b.line(2, y, 6, y - 2, rgb(0xac9469));
            b.line(8, y - 2, 14, y, rgb(0x786847));
            b.line(16, y, 21, y - 2, rgb(0xac9469));
        }
        b.line(3, 17, 6, 14, ink);
        b.line(7, 14, 12, 15, ink);
        b.line(12, 15, 18, 10, ink);
        b.disk(17, 10, 3, rust);
        b.rect(16, 9, 2, 2, cream);
        b.rect(16, 13, 3, 1, rust);
        b.rect(17, 14, 1, 1, rust);
        b.rect(3, 16, 2, 2, ink);
        break;
    case 1: // Manifest
        b.rect(4, 2, 17, 22, k);
        b.rect(3, 1, 17, 22, rgb(0x765039));
        b.rect(4, 2, 15, 20, rgb(0xa87b4a));
        b.rect(5, 3, 13, 17, face);
        b.rect(6, 4, 11, 15, cream);
        b.rect(8, 1, 7, 4, shade);
        b.rect(9, 0, 5, 3, rgb(0x9e9779));
        b.rect(10, 1, 3, 1, k);
        for (int i : {7, 11, 15}) {
            b.rect(7, i, 2, 2, rust);
            b.rect(10, i, 6, 1, ink);
            b.rect(10, i + 1, 4, 1, rgb(0xafa074));
        }
        b.rect(14, 15, 7, 7, rgb(0x624629));
        b.rect(15, 16, 5, 5, rgb(0xb3864b));
        b.line(15, 16, 19, 20, ink);
        b.line(15, 20, 19, 16, ink);
        b.rect(14, 15, 7, 1, rgb(0xdeb371));
        break;
    case 2: // Dossier
        b.rect(1, 4, 10, 4, rgb(0xb8864e));
        b.rect(2, 7, 21, 15, k);
        b.rect(1, 6, 21, 15, rgb(0x9a6d39));
        b.rect(2, 7, 19, 13, face);
        b.rect(4, 5, 12, 14, cream);
        b.rect(5, 6, 10, 11, rgb(0x66614e));
        b.rect(8, 7, 4, 5, k);
        b.rect(7, 8, 6, 3, k);
        b.rect(9, 11, 2, 3, k);
        b.rect(7, 13, 6, 2, k);
        b.rect(6, 14, 8, 3, k);
        b.rect(15, 10, 6, 1, ink);
        b.rect(16, 12, 5, 1, ink);
        b.rect(16, 14, 4, 1, ink);
        b.rect(15, 15, 6, 6, rust);
        b.rect(17, 16, 2, 2, cream);
        b.rect(17, 19, 2, 1, cream);
        b.rect(4, 5, 4, 1, rgb(0xd7a565));
        break;
    default: { // Building plan
        constexpr auto line = rgb(0xb9cbc2);
        b.rect(2, 3, 21, 19, k);
        b.rect(1, 2, 21, 19, rgb(0x587478));
        b.rect(2, 3, 19, 17, rgb(0x364f55));
        b.rect(4, 5, 15, 1, line);
        b.rect(4, 17, 15, 1, line);
        b.rect(4, 5, 1, 13, line);
        b.rect(18, 5, 1, 13, line);
        b.rect(9, 6, 1, 7, line);
        b.rect(5, 12, 8, 1, line);
        b.rect(15, 11, 3, 1, line);
        b.rect(13, 13, 1, 5, line);
        b.rect(1, 1, 3, 21, rgb(0x719092));
        break;
    }
    }
}
