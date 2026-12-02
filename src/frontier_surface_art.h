#pragma once

#include "raid_map_generation.h"
#include "texture.h"
#include <array>
#include <map>
#include <string>
#include <vector>

// Presentation cache for a single frozen sortie. Ground samples use world
// pixels; terrain classification remains on the map's original simulation grid.
class FrontierSurfaceArt {
public:
  enum class SampleMaterial { Concrete, Grass, Paver };
  void drawMaterialSample(SDL_Renderer *, SampleMaterial, const SDL_FRect &) const;
  bool load(SDL_Renderer *, const std::string &assetRoot);
  void draw(SDL_Renderer *, const RaidGeneratedMapLayout &, ContentRect ground,
            ContentRect visible, int columns, int rows, std::uint64_t seed);
  bool replaceStraightCurb(SDL_Renderer *, int localX, int localY,
                           int roadDirection,
                           const SDL_FRect &destination) const;

private:
  struct Stamp {
    int texture;
    SDL_FRect source, destination;
    int turns;
  };
  struct Cell {
    RaidTerrainKind kind{RaidTerrainKind::Dirt};
    bool service{};
  };
  struct Tile {
    bool road{}, protectedArea{}, paver{};
  };
  struct Chunk {
    bool ready{};
    std::vector<Stamp> stamps;
  };
  std::vector<Texture> images_;
  std::map<std::string, int> ids_;
  std::array<std::array<int, 4>, 3> bases_{};
  std::array<int, 4> pavers_{}, damage_{};
  std::array<std::array<int, 8>, 4> curbs_{};
  std::array<int, 4> curbTurns_{};
  std::array<std::array<int, 4>, 8> transitions_{};
  std::array<int, 4> shoulder_{}, greenEdges_{};
  std::array<SDL_Rect, 4> damageCrop_{};
  std::array<SDL_Point, 4> damagePivot_{};
  std::vector<Cell> cells_;
  std::vector<Tile> tiles_;
  std::vector<Chunk> chunks_;
  int columns_{}, rows_{}, width_{}, height_{}, chunkColumns_{};
  float cellWidth_{}, cellHeight_{};
  std::uint64_t hash_{}, seed_{};
  bool loaded_{};
  void prepare(const RaidGeneratedMapLayout &, ContentRect, int, int,
               std::uint64_t);
  void buildChunk(int, int);
  const Cell &cellAt(int px, int py) const;
  unsigned pick(int x, int y, unsigned channel) const;
};
