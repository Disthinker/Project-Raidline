#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Shared native-grid sampling from RL-ART-INTERACTION-AND-DUST-v1 and
// RL-ART-ENVIRONMENT-AGING-v1.1. Neither time nor camera enters the field.
namespace town_supply_aging {
inline float sample(int x, int y, std::uint32_t seed)
{
    std::uint32_t v = (x + 173U) * 0x51e473c5U ^ (y + 433U) * 0x632be5abU ^ seed;
    v = (v ^ (v >> 16)) * 0x7feb352dU;
    v = (v ^ (v >> 15)) * 0x846ca68bU;
    return static_cast<float>(v ^ (v >> 16)) / 4294967296.F;
}

inline float field(int x, int y, float w, float h, std::uint32_t seed)
{
    const int u = static_cast<int>(x / w), v = static_cast<int>(y / h);
    const float dx = x / w - u, dy = y / h - v;
    const auto row = [&](int j) { return std::lerp(sample(u,j,seed), sample(u+1,j,seed), dx); };
    return std::lerp(row(v), row(v+1), dy);
}

inline float quantize(float x, int steps) { return std::round(x * steps) / steps; }
inline float unit(float x) { return std::clamp(x, 0.F, 1.F); }
}
