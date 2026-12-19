#pragma once

#include "math/hyperbolic.hpp"
#include "sim/limits.hpp"
#include "world/sight_bounds.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <optional>

namespace curved::combat_ai {

inline constexpr unsigned max_sight_rays = 16384;
inline constexpr unsigned max_sight_nodes = 32768;
inline constexpr unsigned sight_group_size = 64;
inline constexpr unsigned sight_refresh_ticks = static_cast<unsigned>(1. / limits::step + .5);
inline constexpr unsigned sight_refresh_budget = 256;

enum class SightVerdict : std::uint32_t { Uncertain, Clear, Blocked, TerrainClear };

struct SightRay {
    std::array<float, 4> from, to;
    std::uint32_t samples;
    float angle;
};
// Pack the native endpoints and the sample lattice used by Terrain::line_of_sight.
std::optional<SightRay> sight_ray(const h3::Space &, SightTerrainBounds, h3::Vec from, h3::Vec to, double distance);

// Outward-rounded Klein AABBs in depth-first order. A negative escape marks
// a leaf. Skipping a clear subtree jumps to its escape index.
struct SightNode {
    std::array<float, 4> bounds;
    std::int32_t escape;
};

struct SightScene {
    std::uint32_t world;
    std::uint64_t revision;
    SightTerrainBounds terrain;
    std::span<const SightNode> structures;
};

struct SightStats {
    std::uint64_t batches = 0, rays = 0, ready = 0, late = 0;
    std::uint64_t clear = 0, blocked = 0, terrain_clear = 0, uncertain = 0;
    std::uint64_t used_clear = 0, used_blocked = 0, used_terrain_clear = 0;
    std::uint64_t refreshes = 0, cpu_rays = 0, reused_geometry = 0, deferred = 0;
    std::uint64_t table_clear = 0, table_blocked = 0, table_terrain_only = 0, table_structures_only = 0;
    std::uint64_t table_rows = 0;
    unsigned peak_refreshes_per_tick = 0;
    std::uint64_t cover_table_rays = 0, cover_cpu_rays = 0, cover_deferred = 0, cover_reused = 0;
};

static_assert(sizeof(SightRay) == 40 && sizeof(SightNode) == 20);

} // namespace curved::combat_ai
