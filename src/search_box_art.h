#pragma once

#include "texture.h"
#include "town_reveal.h"
#include "vec2.h"
#include <string>
#include <string_view>
#include <array>

namespace raidline::frontier { enum class BoxKind; }

class SearchBoxArt
{
public:
    bool load(SDL_Renderer *, const std::filesystem::path &root);
    void advance(std::string_view space, float seconds);
    bool draw(SDL_Renderer *, raidline::frontier::BoxKind, bool open, const SDL_FRect &cell,
              Vec2 center, Vec2 eye, TownReveal &pose);

private:
    Texture atlas_;
    std::array<Texture, 3> shadows_;
    struct Cell {
        std::vector<Uint32> rgba;
        std::vector<SDL_Rect> ink;
    };
    std::array<Cell, 6> cells_;
    Texture scratch_;
    std::array<TownFade, 3> fades_;
    std::string space_;
};
