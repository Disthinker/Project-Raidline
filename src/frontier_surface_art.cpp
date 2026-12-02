#include "frontier_surface_art.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace {
constexpr int side = 64, chunkTiles = 16;
constexpr int dx[]{0, 1, 0, -1}, dy[]{-1, 0, 1, 0};
int material(RaidTerrainKind kind) {
  switch (kind) {
  case RaidTerrainKind::Grass:
    return 0;
  case RaidTerrainKind::Dirt:
    return 1;
  case RaidTerrainKind::Concrete:
    return 2;
  default:
    return -1;
  }
}
} // namespace
void FrontierSurfaceArt::drawMaterialSample(SDL_Renderer *renderer, SampleMaterial material,
                                           const SDL_FRect &area) const {
  if (!loaded_) return;
  int index = bases_[2][0];
  if (material == SampleMaterial::Grass) index = bases_[0][0];
  if (material == SampleMaterial::Paver) index = pavers_[0];
  SDL_RenderTextureTiled(renderer, images_[index].get(), nullptr, 1.0f, &area);
}

unsigned FrontierSurfaceArt::pick(int x, int y, unsigned channel) const {
  std::uint64_t v = seed_ ^
                    (std::uint64_t(unsigned(x)) * 0x9e3779b185ebca87ULL) ^
                    (std::uint64_t(unsigned(y)) * 0xc2b2ae3d27d4eb4fULL) ^
                    (std::uint64_t(channel) * 0x165667b19e3779f9ULL);
  v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9ULL;
  v = (v ^ (v >> 27)) * 0x94d049bb133111ebULL;
  return static_cast<unsigned>(v ^ (v >> 31));
}
const FrontierSurfaceArt::Cell &FrontierSurfaceArt::cellAt(int px,
                                                           int py) const {
  const int x = std::clamp(static_cast<int>(px / cellWidth_), 0, columns_ - 1);
  const int y = std::clamp(static_cast<int>(py / cellHeight_), 0, rows_ - 1);
  return cells_[y * columns_ + x];
}
void FrontierSurfaceArt::prepare(const RaidGeneratedMapLayout &layout,
                                 ContentRect ground, int cols, int rows,
                                 std::uint64_t seed) {
  hash_ = layout.layoutHash;
  seed_ = seed;
  columns_ = cols;
  rows_ = rows;
  cellWidth_ = ground.size.x / cols;
  cellHeight_ = ground.size.y / rows;
  width_ = static_cast<int>(std::ceil(ground.size.x / side));
  height_ = static_cast<int>(std::ceil(ground.size.y / side));
  chunkColumns_ = (width_ + chunkTiles - 1) / chunkTiles;
  cells_.assign(cols * rows, {});
  tiles_.assign(width_ * height_, {});
  chunks_.assign(chunkColumns_ * ((height_ + chunkTiles - 1) / chunkTiles), {});
  for (const auto &s : layout.terrainSpans)
    if (s.row < rows)
      for (int x = s.firstColumn; x < std::min(cols, s.firstColumn + s.length);
           ++x)
        cells_[s.row * cols + x].kind = s.kind;
  for (const auto &district : layout.districts) {
    if (district.kind != RaidDistrictKind::RoadsideService &&
        district.kind != RaidDistrictKind::Highway)
      continue;
    for (const auto &s : district.cells)
      if (s.row < rows)
        for (int x = s.firstColumn;
             x < std::min(cols, s.firstColumn + s.length); ++x)
          cells_[s.row * cols + x].service = true;
  }
  for (const auto &r : layout.roadNetwork) {
    const int half = raidRoadHalfWidthTiles(r.kind);
    for (int y = std::max(0, r.y1 - half); y < std::min(height_, r.y2 + half);
         ++y)
      for (int x = std::max(0, r.x1 - half); x < std::min(width_, r.x2 + half);
           ++x)
        tiles_[y * width_ + x].road = true;
  }
  auto protect = [&](ContentRect area) {
    const float x = area.position.x - ground.position.x,
                y = area.position.y - ground.position.y;
    for (int j = std::max(0, int(std::floor(y / side)));
         j < std::min(height_, int(std::ceil((y + area.size.y) / side))); ++j)
      for (int i = std::max(0, int(std::floor(x / side)));
           i < std::min(width_, int(std::ceil((x + area.size.x) / side))); ++i)
        tiles_[j * width_ + i].protectedArea = true;
  };
  for (const auto &a : layout.anchorPlacements)
    protect(a.bounds);
  for (const auto &p : layout.props)
    protect(p.bounds);
  for (const auto &l : layout.landmarks)
    for (const auto &r : l.structures)
      protect(r);
  for (int y = 0; y < height_; ++y)
    for (int x = 0; x < width_; ++x) {
      auto &t = tiles_[y * width_ + x];
      if (t.road || t.protectedArea)
        continue;
      const int px = x * side, py = y * side;
      bool concrete = true, service = true;
      for (int oy : {0, 63})
        for (int ox : {0, 63}) {
          const auto &c = cellAt(px + ox, py + oy);
          concrete &= c.kind == RaidTerrainKind::Concrete;
          service &= c.service;
        }
      if (!concrete)
        continue;
      bool sidewalk = false;
      for (int d = 0; d < 4; ++d) {
        const int i = x + dx[d], j = y + dy[d];
        sidewalk |= i >= 0 && j >= 0 && i < width_ && j < height_ &&
                    tiles_[j * width_ + i].road;
      }
      t.paver = sidewalk || service;
    }
}
void FrontierSurfaceArt::buildChunk(int cx, int cy) {
  auto &chunk = chunks_[cy * chunkColumns_ + cx];
  chunk.ready = true;
  auto add = [&](int id, int x, int y, int w, int h, int sx, int sy,
                 int turns) {
    chunk.stamps.push_back({id,
                            {float(sx), float(sy), float(w), float(h)},
                            {float(x), float(y), float(w), float(h)},
                            turns});
  };
  for (int y = cy * chunkTiles; y < std::min(height_, (cy + 1) * chunkTiles);
       ++y)
    for (int x = cx * chunkTiles; x < std::min(width_, (cx + 1) * chunkTiles);
         ++x) {
      const auto &t = tiles_[y * width_ + x];
      if (t.road)
        continue;
      const int px = x * side, py = y * side;
      if (t.paver) {
        add(pavers_[pick(x, y, 1) % 4], px, py, 64, 64, 0, 0, 0);
        if (pick(x, y, 2) % 41 == 0) {
          const unsigned i = pick(x, y, 3) % 4;
          const auto &crop = damageCrop_[i];
          const auto &pivot = damagePivot_[i];
          const int ax = i == 3 ? 32 : ((pick(x, y, 4) & 1) ? 48 : 16);
          const int ay = i == 3 ? 32 : ((pick(x, y, 5) & 1) ? 46 : 15);
          add(damage_[i], px + ax - (pivot.x - crop.x),
              py + ay - (pivot.y - crop.y), crop.w, crop.h, crop.x, crop.y,
              pick(x, y, 6) % 4);
        }
        continue;
      }
      const auto center = cellAt(px + 32, py + 32).kind;
      bool safe = true;
      for (int oy : {0, 63})
        for (int ox : {0, 63}) {
          const auto k = cellAt(px + ox, py + oy).kind;
          safe &= k == RaidTerrainKind::Dirt || k == RaidTerrainKind::Grass;
        }
      if (safe && !t.protectedArea) {
        // These two materials share an authored transition. Give its
        // transparent pixels a single native underlay, so the 80-unit boundary
        // cannot show through.
        const int base = material(center);
        add(bases_[base][pick(x, y, 10 + base) % 4], px, py, 64, 64, 0, 0, 0);
      } else {
        // Clip native texture pixels where a 64 px art tile crosses an 80-unit
        // semantic boundary.
        for (int sy = py; sy < py + side;) {
          const int row = int(sy / cellHeight_);
          int ey = std::min(
              py + side,
              std::max(sy + 1, int(std::ceil((row + 1) * cellHeight_))));
          for (int sx = px; sx < px + side;) {
            const int col = int(sx / cellWidth_);
            int ex = std::min(
                px + side,
                std::max(sx + 1, int(std::ceil((col + 1) * cellWidth_))));
            const int kind = material(cellAt(sx, sy).kind);
            if (kind >= 0)
              add(bases_[kind][pick(x, y, 10 + kind) % 4], sx, sy, ex - sx,
                  ey - sy, sx - px, sy - py, 0);
            sx = ex;
          }
          sy = ey;
        }
      }
      if (t.protectedArea)
        continue;
      auto tileAt = [&](int i, int j) -> const Tile * {
        return i >= 0 && j >= 0 && i < width_ && j < height_
                   ? &tiles_[j * width_ + i]
                   : nullptr;
      };
      auto kindAt = [&](int i, int j, RaidTerrainKind expected) {
        const auto *u = tileAt(i, j);
        return u && !u->road && !u->paver && !u->protectedArea &&
               cellAt(i * side + 32, j * side + 32).kind == expected;
      };
      if (!safe)
        continue;
      std::array<bool, 4> adjacent{};
      for (int d = 0; d < 4; ++d)
        adjacent[d] = kindAt(x + dx[d], y + dy[d], RaidTerrainKind::Grass);
      if (center == RaidTerrainKind::Dirt) {
        const int n = int(std::count(adjacent.begin(), adjacent.end(), true));
        for (int d = 0; d < 4; ++d) {
          const int previous = (d + 3) % 4;
          if (n == 1 && adjacent[d]) {
            const unsigned variant = pick(x, y, 31) % 13;
            add(transitions_[variant < 10 ? variant % 3 : variant - 7][d], px,
                py, 64, 64, 0, 0, 0);
            break;
          }
          if (n == 2 && adjacent[d] && adjacent[previous]) {
            add(transitions_[6][d], px, py, 64, 64, 0, 0, 0);
            break;
          }
          if (n == 0 &&
              kindAt(x + dx[d] + dx[previous], y + dy[d] + dy[previous],
                     RaidTerrainKind::Grass)) {
            add(transitions_[7][d], px, py, 64, 64, 0, 0, 0);
            break;
          }
        }
      } else if (center == RaidTerrainKind::Grass) {
        // A complete two-by-two east-facing shoulder. The group is selected
        // once for its origin and only at an uninterrupted two-tile vertical
        // border.
        const int gx = x - x % 2, gy = y - y % 2;
        bool fits = pick(gx, gy, 42) % 9 == 0;
        for (int j = 0; j < 2 && fits; ++j) {
          fits = kindAt(gx - 1, gy + j, RaidTerrainKind::Dirt) &&
                 kindAt(gx, gy + j, RaidTerrainKind::Grass) &&
                 kindAt(gx + 1, gy + j, RaidTerrainKind::Grass);
        }
        if (fits) {
          add(shoulder_[(y - gy) * 2 + x - gx], px, py, 64, 64, 0, 0, 0);
          continue;
        }
        for (int d = 0; d < 4; ++d) {
          const auto *other = tileAt(x + dx[d], y + dy[d]);
          if (other && other->paver) {
            add(greenEdges_[pick(x, y, 8) % 4], px, py, 64, 64, 0, 0, d);
            break;
          }
        }
      }
    }
}
bool FrontierSurfaceArt::replaceStraightCurb(SDL_Renderer *renderer, int x,
                                             int y, int direction,
                                             const SDL_FRect &dst) const {
  if (!loaded_ || x < 0 || y < 0 || x >= width_ || y >= height_ ||
      !tiles_[y * width_ + x].paver)
    return false;
  return SDL_RenderTextureRotated(
      renderer, images_[curbs_[direction][pick(x, y, 22) % 8]].get(), nullptr,
      &dst, 90.0 * curbTurns_[direction], nullptr, SDL_FLIP_NONE);
}
void FrontierSurfaceArt::draw(SDL_Renderer *renderer,
                              const RaidGeneratedMapLayout &layout,
                              ContentRect ground, ContentRect visible, int cols,
                              int rows, std::uint64_t seed) {
  if (!loaded_ || cols <= 0 || rows <= 0)
    return;
  if (chunks_.empty() || hash_ != layout.layoutHash || seed_ != seed)
    prepare(layout, ground, cols, rows, seed);
  const float vx = visible.position.x - ground.position.x,
              vy = visible.position.y - ground.position.y;
  const int span = side * chunkTiles;
  for (int cy = std::max(0, int(std::floor(vy / span)));
       cy <=
       std::min((height_ - 1) / chunkTiles, int((vy + visible.size.y) / span));
       ++cy)
    for (int cx = std::max(0, int(std::floor(vx / span)));
         cx <= std::min(chunkColumns_ - 1, int((vx + visible.size.x) / span));
         ++cx) {
      auto &chunk = chunks_[cy * chunkColumns_ + cx];
      if (!chunk.ready)
        buildChunk(cx, cy);
      for (const auto &s : chunk.stamps) {
        SDL_FRect dst = s.destination;
        if (dst.x + dst.w <= vx || dst.y + dst.h <= vy ||
            dst.x >= vx + visible.size.x || dst.y >= vy + visible.size.y)
          continue;
        dst.x += ground.position.x;
        dst.y += ground.position.y;
        SDL_RenderTextureRotated(renderer, images_[s.texture].get(), &s.source,
                                 &dst, s.turns * 90.0, nullptr, SDL_FLIP_NONE);
      }
    }
}

bool FrontierSurfaceArt::load(SDL_Renderer *renderer, const std::string &root) {
  *this = FrontierSurfaceArt{};
  const std::string dir = root + "maps/outdoor_surfaces/v1/";
  std::ifstream stream(dir + "surfaces.json");
  if (!stream)
    return false;
  try {
    const auto doc = nlohmann::json::parse(stream);
    if (doc.at("schema_version") != 1 || doc.at("tile_size_px") != 64 ||
        doc.at("package_id") != "RL-ART-PROC-OUTDOOR-SURFACES-v1")
      return false;
    const auto &entries = doc.at("textures");
    auto image = [&](const std::string &name) {
      if (const auto it = ids_.find(name); it != ids_.end())
        return it->second;
      const auto &meta = entries.at(name);
      if (meta.at("file") != name)
        throw std::runtime_error("surface filename");
      Texture tex{IMG_LoadTexture(renderer, (dir + name).c_str())};
      if (!tex.valid() || tex.get()->w != 64 || tex.get()->h != 64)
        throw std::runtime_error("missing or invalid surface tile " + name);
      SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_NEAREST);
      int id = static_cast<int>(images_.size());
      ids_[name] = id;
      images_.push_back(std::move(tex));
      return id;
    };
    constexpr std::array materials{"grass", "dirt", "concrete"};
    constexpr std::array decals{"chip_corner_v8", "missing_half_v8",
                                "split_slab_v9", "scattered_bits_v8"};
    constexpr std::array sides{"north", "east", "south", "west"};
    constexpr std::array shapes{
        "quiet_a",      "quiet_b",     "quiet_c",           "notch_small",
        "notch_medium", "notch_large", "corner_concave_se", "corner_convex_nw"};
    constexpr std::array degrees{"000", "090", "180", "270"};
    for (int i = 0; i < 4; ++i) {
      const auto suffix = "_0" + std::to_string(i + 1) + ".png";
      for (int m = 0; m < 3; ++m)
        bases_[m][i] = image(materials[m] + suffix);
      pavers_[i] = image("paver_granite_v7" + suffix);
      greenEdges_[i] = image("paving_green_edge_granite_v7" + suffix);
      std::string file = std::string(decals[i]) + ".png";
      damage_[i] = image(file);
      const auto rect =
          entries.at(file).at("source_crop_xyxy").get<std::array<int, 4>>();
      const auto pivot =
          entries.at(file).at("rotation_pivot_px").get<std::array<int, 2>>();
      damageCrop_[i] = {rect[0], rect[1], rect[2] - rect[0], rect[3] - rect[1]};
      damagePivot_[i] = {pivot[0], pivot[1]};
      shoulder_[i] = image("dirt_shoulder_v6_" + std::to_string(i % 2) + "_" +
                           std::to_string(i / 2) + ".png");
      const auto &curb =
          doc.at("curb_by_placement_side").at(sides[(i + 2) % 4]);
      auto pattern = curb.at("file_pattern").get<std::string>();
      auto pos = pattern.find("{variant:02}");
      if (pos == std::string::npos)
        return false;
      curbTurns_[i] = curb.at("rotation_cw").get<int>() / 90;
      for (int n = 0; n < 8; ++n) {
        auto name = pattern;
        name.replace(pos, 12, "0" + std::to_string(n + 1));
        curbs_[i][n] = image(name);
      }
      for (int j = 0; j < 8; ++j)
        transitions_[j][i] = image(std::string("grass_dirt_v2_") + shapes[j] +
                                   "_r" + degrees[i] + ".png");
    }
  } catch (const std::exception &ex) {
    SDL_Log("Optional Frontier surface pack unavailable: %s", ex.what());
    *this = FrontierSurfaceArt{};
    return false;
  }
  loaded_ = true;
  return true;
}
