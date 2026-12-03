#include "ui_pixel_font.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <fstream>
#include <iterator>

UiPixelFont::~UiPixelFont() {
    if (face_) FT_Done_Face(face_);
    if (library_) FT_Done_FreeType(library_);
}

bool UiPixelFont::load(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return false;
    bytes_.assign(std::istreambuf_iterator<char>(input), {});
    return !bytes_.empty() && FT_Init_FreeType(&library_) == 0 &&
        FT_New_Memory_Face(library_,bytes_.data(),static_cast<FT_Long>(bytes_.size()),0,&face_) == 0 &&
        FT_Set_Pixel_Sizes(face_,0,12) == 0;
}

const UiPixelFont::Glyph& UiPixelFont::glyph(Uint32 codepoint) {
    const auto [entry, inserted] = glyphs_.try_emplace(codepoint);
    auto& out = entry->second;
    if (!inserted) return out;
    if (FT_Load_Char(face_,codepoint,FT_LOAD_RENDER | FT_LOAD_TARGET_MONO | FT_LOAD_MONOCHROME)) {
        out.advance = 12;
        return out;
    }
    const auto slot = face_->glyph;
    const auto& bitmap = slot->bitmap;
    out.advance = static_cast<int>(slot->advance.x >> 6);
    out.left = slot->bitmap_left;
    out.top = slot->bitmap_top;
    out.width = static_cast<int>(bitmap.width);
    out.height = static_cast<int>(bitmap.rows);
    out.pixels.resize(out.width * out.height);
    for (int y=0; y<out.height; ++y) {
        const auto* row = bitmap.buffer + y * bitmap.pitch;
        for (int x=0; x<out.width; ++x)
            out.pixels[y*out.width+x] = (row[x/8] & (0x80u >> (x%8))) != 0;
    }
    return out;
}

int UiPixelFont::width(std::string_view text) {
    auto* cursor = text.data();
    auto remaining = text.size();
    int advance = 0;
    while (remaining) {
        const auto codepoint = SDL_StepUTF8(&cursor,&remaining);
        if (!codepoint) break;
        advance += glyph(codepoint).advance;
    }
    return advance;
}

Texture UiPixelFont::rasterize(SDL_Renderer* renderer, std::string_view text, SDL_Color color) {
    const auto metrics = face_->size->metrics;
    const int ascent = static_cast<int>(metrics.ascender >> 6);
    const int height = ascent - static_cast<int>(metrics.descender >> 6);
    const int w = width(text);
    if (w <= 0) return {};
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(w,height,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    if (!surface) return {};
    SDL_ClearSurface(surface.get(),0,0,0,0);
    auto* pixels = static_cast<Uint32*>(surface->pixels);
    const auto tint = SDL_MapSurfaceRGBA(surface.get(),color.r,color.g,color.b,color.a);
    const auto stride = surface->pitch / static_cast<int>(sizeof(Uint32));
    auto* cursor = text.data();
    auto remaining = text.size();
    int pen = 0;
    while (remaining) {
        const auto codepoint = SDL_StepUTF8(&cursor,&remaining);
        if (!codepoint) break;
        const auto& g = glyph(codepoint);
        const int left = pen + g.left, top = ascent - g.top;
        for (int y=std::max(0,-top); y<std::min(g.height,height-top); ++y) {
            for (int x=std::max(0,-left); x<std::min(g.width,w-left); ++x)
                if (g.pixels[y*g.width+x]) pixels[(top+y)*stride+left+x] = tint;
        }
        pen += g.advance;
    }
    Texture result{SDL_CreateTextureFromSurface(renderer,surface.get())};
    if (result.valid()) SDL_SetTextureScaleMode(result.get(),SDL_SCALEMODE_NEAREST);
    return result;
}
