#pragma once

#include "texture.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <string_view>
#include <unordered_map>
#include <vector>

struct FT_LibraryRec_;
struct FT_FaceRec_;

// The authored font is built on a 12-pixel grid. Cache that strike once per glyph.
class UiPixelFont {
public:
    static constexpr char asset[] = "ui/fonts/fusion-pixel-12px-proportional-zh_hans.otf";
    UiPixelFont() = default;
    ~UiPixelFont();
    UiPixelFont(const UiPixelFont&) = delete;
    UiPixelFont& operator=(const UiPixelFont&) = delete;
    bool load(const std::filesystem::path& file);
    int width(std::string_view text);
    Texture rasterize(SDL_Renderer* renderer, std::string_view text, SDL_Color color);

private:
    struct Glyph {
        int advance{}, left{}, top{}, width{}, height{};
        std::vector<Uint8> pixels;
    };
    const Glyph& glyph(Uint32 codepoint);
    std::vector<unsigned char> bytes_;
    FT_LibraryRec_* library_{};
    FT_FaceRec_* face_{};
    std::unordered_map<Uint32,Glyph> glyphs_;
};
