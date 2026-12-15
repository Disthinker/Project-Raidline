#pragma once

#include "texture.h"
#include <array>

namespace raidline::frontier { enum class BoxKind; }

class SearchBoxArt
{
public:
    bool load(SDL_Renderer *, const std::filesystem::path &root);
    bool draw(SDL_Renderer *, raidline::frontier::BoxKind, bool open, const SDL_FRect &cell) const;

private:
    Texture atlas_;
    std::array<Texture, 3> shadows_;
};
