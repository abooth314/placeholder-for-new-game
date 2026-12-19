#pragma once
#include "math/hyperbolic.hpp"
#include <cstdint>
#include <memory>
#include <span>

namespace curved {
class Terrain;
struct TerrainRay {
    h3::Vec from, to;
    bool clear = false;
};
bool terrain_sight(const Terrain &, h3::Vec from, h3::Vec to, std::uint32_t epoch, std::uint64_t revision);
// For immutable opted-in recipes only. Results have the same order as the
// inputs. Rays and all terrain references are released before returning.
class TerrainSightBatch {
    class Workers;
    std::unique_ptr<Workers> workers_;
  public:
    TerrainSightBatch();
    ~TerrainSightBatch();
    void run(const Terrain &, std::span<TerrainRay>, std::uint32_t epoch, std::uint64_t revision);
};
} // namespace curved
