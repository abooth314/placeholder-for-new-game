#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace curved {

inline constexpr double sight_terrain_margin = .05;
inline constexpr double sight_terrain_spacing = .7;
inline constexpr double sight_structure_spacing = .25;
inline constexpr double sight_probe_radius = .035, sight_probe_height = .07;
inline constexpr double sight_probe_reach = sight_probe_radius + sight_probe_height;

// Bounds in the native normal coordinate y = sinh(height / L). Lower bounds
// already exclude sites where an excavation can make a below-grade sample clear.
// The grid axes are B.x and B.z/B.t on the reference hyperboloid B.
struct SightTerrainBounds {
    unsigned side;
    float x_min, x_step, z_min, z_step;
    std::span<const std::array<float, 2>> heights;
};

// Bounds on a volume in the 3D Klein chart. H3 geodesics are straight here.
struct SightVolume {
    std::array<double, 3> low, high;
};

enum class SightCoverage : std::uint8_t { Unknown, Clear, Blocked };

inline double sight_sample_span(const SightVolume &from, const SightVolume &to) {
    double span = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const double forward = to.low[axis] - from.high[axis], backward = from.low[axis] - to.high[axis];
        if (forward > span)
            span = forward;
        if (backward > span)
            span = backward;
    }
    return span;
}

} // namespace curved
