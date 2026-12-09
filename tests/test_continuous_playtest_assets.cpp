#include "content_registry.h"
#include "frontier_road_art.h"
#include "explosion_smoke_c.h"
#include "frontier_surface_art.h"
#include "raid_urban_wildlife_art.h"
#include "ui_gunsmith_art.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <memory>

TEST(ContinuousPlaytestAssets, PackagedContentAndAllGraphicsLoadTogether)
{
    // Default to the game's deployed assets. The release check points the same test
    // at the staged desktop package before switching the shortcut.
    const char *overridePath = SDL_getenv("RAIDLINE_VERIFY_ASSET_ROOT");
    const auto root = overridePath ? std::filesystem::u8path(overridePath)
                                   : std::filesystem::u8path(SDL_GetBasePath()) / "assets";
    SCOPED_TRACE(root.string());
    std::ifstream contentFile(root / "content/v1/core.json");
    ASSERT_TRUE(contentFile);
    const auto packagedContent = nlohmann::json::parse(contentFile);
    ASSERT_TRUE(packagedContent == nlohmann::json::parse(publishedContentJson()))
        << "The packaged item definitions differ from the registry compiled into the game.";

    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
    Surface surface(SDL_CreateSurface(128, 128, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    ASSERT_TRUE(surface);
    Renderer renderer(SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    ASSERT_TRUE(renderer) << SDL_GetError();

    const std::string assetDirectory = root.generic_string() + "/";
    FrontierRoadArt roads;
    FrontierSurfaceArt surfaces;
    RaidUrbanWildlifeArt birds;
    ExplosionSmokeC explosions;
    UiGunsmithArt gunsmith;
    ASSERT_TRUE(roads.load(renderer.get(), assetDirectory));
    ASSERT_TRUE(surfaces.load(renderer.get(), assetDirectory));
    ASSERT_TRUE(birds.load(renderer.get(), root));
    ASSERT_TRUE(explosions.load(root/"vfx/explosion_smoke_c_v1"));
    ASSERT_TRUE(gunsmith.load(renderer.get(), root / "gunsmith/v1"));
    ASSERT_TRUE(gunsmith.loadHeldScalePilot(renderer.get(), root / "gunsmith/held_scale_pilot_v1"));

    std::ifstream catalogFile(root / "gunsmith/v1/catalog.json");
    const auto catalog = nlohmann::json::parse(catalogFile);
    ASSERT_EQ(catalog.at("guns").size(), 8U);
    ASSERT_EQ(catalog.at("parts").size(), 15U);
    for (const auto group : {"guns", "parts"})
    {
        for (const auto &[id, entry] : catalog.at(group).items())
        {
            SCOPED_TRACE(id);
            const auto &item = publishedContentRegistry().item(ItemDefinitionId{id});
            ASSERT_TRUE(item.visualAssetsPublished);
            EXPECT_TRUE(loadInventoryTexture(renderer.get(), root / item.inventoryTexturePath).valid());
            EXPECT_TRUE(loadInventoryTexture(renderer.get(), root / item.worldTexturePath).valid());
        }
    }
}
