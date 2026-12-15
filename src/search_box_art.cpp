#include "search_box_art.h"
#include "frontier_scene_projection.h"

#include <SDL3/SDL.h>

bool SearchBoxArt::load(SDL_Renderer *renderer, const std::filesystem::path &root)
{
    *this = {};
    const auto folder = root / "maps/search_boxes/v1";
    const auto read = [&](const std::filesystem::path &path, int w, int h) -> Texture {
        auto image = loadInventoryTexture(renderer, folder / path);
        float width{}, height{};
        if (!image.valid() || !SDL_GetTextureSize(image.get(), &width, &height) ||
            width != w || height != h ||
            !SDL_SetTextureScaleMode(image.get(), SDL_SCALEMODE_NEAREST))
            return {};
        return image;
    };
    auto atlas = read("atlas.png", 192, 128);
    if (!atlas.valid()) return false;
    constexpr std::array names{"CT06_shadow.png", "CT22_shadow.png", "CT23_shadow.png"};
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        shadows_[i] = read(std::filesystem::path{"shadows"} / names[i], 64, 64);
        if (!shadows_[i].valid()) return false;
    }
    atlas_ = std::move(atlas);
    return true;
}

bool SearchBoxArt::draw(SDL_Renderer *renderer, raidline::frontier::BoxKind kind, bool open,
                        const SDL_FRect &cell) const
{
    if (!atlas_.valid()) return false;
    using enum raidline::frontier::BoxKind;
    const std::size_t column = kind == Storage ? 0 : kind == Lockbox ? 1 : 2;
    const SDL_FRect source{64.F * column, open ? 64.F : 0.F, 64.F, 64.F};
    return SDL_RenderTexture(renderer, shadows_[column].get(), nullptr, &cell) &&
           SDL_RenderTexture(renderer, atlas_.get(), &source, &cell);
}
