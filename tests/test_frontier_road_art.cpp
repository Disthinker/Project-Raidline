#include "frontier_road_art.h"
#include "frontier_surface_art.h"

#include <SDL3/SDL.h>
#include <filesystem>
#include <gtest/gtest.h>
#include <memory>

TEST(FrontierRoadArtTest, SoftwareRendererLeavesClosedTArmUnpaved) {
  // East-west main route with a south approach. Place the junction near
  // the camera so each sample also exercises world-to-viewport translation.
  RaidGeneratedMapLayout layout;
  layout.layoutHash = 17;
  layout.roadNetwork = {{0, 20, 20, 20, RaidOutdoorRoadKind::Primary},
                        {20, 20, 40, 20, RaidOutdoorRoadKind::Primary},
                        {20, 20, 20, 40, RaidOutdoorRoadKind::Secondary}};
  std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
      SDL_CreateSurface(1024, 1024, SDL_PIXELFORMAT_RGBA32),
      SDL_DestroySurface);
  ASSERT_NE(surface, nullptr);
  std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
      SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
  ASSERT_NE(renderer, nullptr);
  FrontierRoadArt art;
  const auto assets =
      std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
  ASSERT_TRUE(art.load(renderer.get(), assets.generic_string() + "/"))
      << SDL_GetError();
  ASSERT_TRUE(SDL_SetRenderDrawColor(renderer.get(), 1, 2, 3, 255));
  ASSERT_TRUE(SDL_RenderClear(renderer.get()));
  const SDL_Rect viewport{-768, -768, 2560, 2560};
  ASSERT_TRUE(SDL_SetRenderViewport(renderer.get(), &viewport));
  art.draw(renderer.get(), layout, {{0, 0}, {2560, 2560}},
           {{768, 768}, {1024, 1024}});
  ASSERT_TRUE(SDL_RenderPresent(renderer.get()));
  auto paved = [&](int x, int y) {
    Uint8 r{}, g{}, b{}, a{};
    EXPECT_TRUE(SDL_ReadSurfacePixel(surface.get(), x, y, &r, &g, &b, &a));
    return r != 1 || g != 2 || b != 3;
  };
  EXPECT_FALSE(paved(512, 100)); // closed north
  EXPECT_TRUE(paved(512, 900));  // open south
  EXPECT_TRUE(paved(100, 512));  // west
  EXPECT_TRUE(paved(900, 512));  // east
}

TEST(FrontierRoadArtTest, SurfacePackIsOptionalAndPreservesRoadAndWaterPixels) {
  RaidGeneratedMapLayout layout;
  layout.layoutHash = 232;
  for (unsigned short row = 0; row < 8; ++row) {
    layout.terrainSpans.push_back({row, 0, 4, RaidTerrainKind::Grass});
    layout.terrainSpans.push_back({row, 4, 2, RaidTerrainKind::Dirt});
    layout.terrainSpans.push_back({row, 6, 2, RaidTerrainKind::Puddle});
  }
  layout.roadNetwork = {{1, 3, 7, 3, RaidOutdoorRoadKind::Access}};
  std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
      SDL_CreateSurface(640, 640, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
  ASSERT_TRUE(pixels);
  std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
      SDL_CreateSoftwareRenderer(pixels.get()), SDL_DestroyRenderer);
  ASSERT_TRUE(renderer);
  FrontierSurfaceArt art;
  const ContentRect area{{0, 0}, {640, 640}};
  SDL_SetRenderDrawColor(renderer.get(), 1, 2, 3, 255);
  SDL_RenderClear(renderer.get());
  auto red = [&](int x, int y) {
    Uint8 r{}, g{}, b{}, a{};
    EXPECT_TRUE(SDL_ReadSurfacePixel(pixels.get(), x, y, &r, &g, &b, &a));
    return r;
  };
  ASSERT_FALSE(art.load(renderer.get(), "missing-pack/"));
  art.draw(renderer.get(), layout, area, area, 8, 8, 42);
  SDL_RenderPresent(renderer.get());
  EXPECT_EQ(red(22, 22), 1);
  const auto assets =
      std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
  ASSERT_TRUE(art.load(renderer.get(), assets.generic_string() + "/"));
  art.draw(renderer.get(), layout, area, area, 8, 8, 42);
  SDL_RenderPresent(renderer.get());
  const auto grass = red(22, 22);
  EXPECT_NE(grass, 1);
  EXPECT_NE(red(390, 540), 1);
  EXPECT_EQ(red(600, 600), 1);
  EXPECT_EQ(red(196, 196), 1);
  art.draw(renderer.get(), layout, area, area, 8, 8, 42);
  SDL_RenderPresent(renderer.get());
  EXPECT_EQ(red(22, 22), grass);
}
