#pragma once

#include "ui_gunsmith_art.h"
#include "item_definition.h"

// Resolve game IDs first. The image compositor never chooses compatible parts.
[[nodiscard]] std::optional<UiGunsmithArt::Sprite> composeNativeGun(
    SDL_Renderer*, const std::filesystem::path& root, std::string_view gun,
    const std::vector<std::string>& partIds, bool left, bool held);

// The world mask and rendered quad must cover the same extent, including
// suppressor, optic and magazine. This does not change the pickup bounds.
struct NativeGroundArt {
    SDL_Texture* texture{};
    SDL_FRect source{};
    [[nodiscard]] Vec2 size(ItemOrientation orientation) const;
    bool draw(SDL_Renderer*,SDL_FRect,ItemOrientation) const;
};
[[nodiscard]] NativeGroundArt nativeGroundArt(const ItemDefinition&,
    const UiGunsmithArt::Sprite* assembly, const Texture* loose);
