#pragma once
#include "view/camera.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace curved {
// Consecutive ranges preserve the original draw order, including equal-depth
// shore, excavation and water faces. Bounds enclose every referenced vertex;
// they are observer-only boxes in ambient coordinates, not simulation paths.
struct TerrainChunk {
    std::size_t first = 0, count = 0;
    std::array<double, 4> low{}, high{};
    bool bounded = true;
};

inline std::vector<TerrainChunk> terrain_chunks(std::span<const h3::Vec> points,
                                                std::span<const std::uint32_t> indices,
                                                std::size_t triangles_per_chunk = 4096) {
    if (!triangles_per_chunk || indices.size() % 3)
        throw std::invalid_argument("Invalid terrain chunk input");
    std::vector<TerrainChunk> result;
    const auto limit = triangles_per_chunk * 3;
    for (std::size_t first = 0; first < indices.size();) {
        TerrainChunk chunk;
        chunk.first = first;
        chunk.count = std::min(limit, indices.size() - first);
        chunk.low.fill(std::numeric_limits<double>::infinity());
        chunk.high.fill(-std::numeric_limits<double>::infinity());
        for (std::size_t i = first; i < first + chunk.count; ++i) {
            if (indices[i] >= points.size())
                throw std::out_of_range("Terrain chunk index is outside its vertex buffer");
            const auto p = points[indices[i]];
            const std::array values{p.t, p.x, p.y, p.z};
            for (std::size_t j = 0; j < values.size(); ++j) {
                if (!std::isfinite(values[j])) chunk.bounded = false;
                chunk.low[j] = std::min(chunk.low[j], values[j]);
                chunk.high[j] = std::max(chunk.high[j], values[j]);
            }
        }
        result.push_back(chunk);
        first += chunk.count;
    }
    return result;
}

class TerrainClip {
  public:
    // Equal shader-derived planes admit exactly the same immutable ranges.
    // This also covers lens shifts, far depth and the native camera basis.
    bool operator==(const TerrainClip &) const = default;
    explicit TerrainClip(const Camera &camera) {
        // The initial optimized path covers H3. Other geometries deliberately
        // submit all terrain until their own projection is separately qualified.
        if (!camera.space.hyperbolic()) return;
        const auto [near_depth, far_depth] = camera.inverse_depth_bounds();
        const double focal = 1. / std::tan(camera.fov * .5);
        // Match the float uniforms used by the terrain vertex shader.
        const double x = static_cast<float>(focal / camera.aspect);
        const double y = static_cast<float>(focal);
        const double ox = static_cast<float>(camera.projection_offset[0]);
        const double oy = static_cast<float>(camera.projection_offset[1]);
        const double depth_a = static_cast<float>((near_depth + far_depth) / (near_depth - far_depth));
        const double depth_b = static_cast<float>(2. / (near_depth - far_depth));
        const std::array planes{std::array{0., x, 0., 1. + ox}, std::array{0., -x, 0., 1. - ox},
                                std::array{0., 0., y, 1. + oy}, std::array{0., 0., -y, 1. - oy},
                                std::array{-depth_b, 0., 0., depth_a + 1.},
                                std::array{depth_b, 0., 0., 1. - depth_a}};
        constexpr std::array basis{h3::Vec{1, 0, 0, 0}, h3::Vec{0, 1, 0, 0},
                                   h3::Vec{0, 0, 1, 0}, h3::Vec{0, 0, 0, 1}};
        for (std::size_t axis = 0; axis < basis.size(); ++axis) {
            const auto q = camera.coordinates(basis[axis]);
            for (std::size_t plane = 0; plane < planes.size(); ++plane)
                for (std::size_t component = 0; component < q.size(); ++component)
                    planes_[plane][axis] += planes[plane][component] * q[component];
        }
        active_ = true;
        for (const auto &plane : planes_)
            for (double coefficient : plane)
                active_ &= std::isfinite(coefficient);
    }

    bool visible(const TerrainChunk &chunk) const {
        if (!active_ || !chunk.bounded) return true;
        for (const auto &plane : planes_) {
            double maximum = 0., magnitude = 0.;
            for (std::size_t axis = 0; axis < plane.size(); ++axis) {
                const double value = plane[axis] * (plane[axis] >= 0. ? chunk.high[axis] : chunk.low[axis]);
                maximum += value;
                magnitude += std::abs(value);
            }
            // The GPU converts the camera coordinates and projection to
            // floats. Keep a generous relative margin at clipping boundaries.
            if (std::isfinite(maximum) && maximum < -2e-5 * (1. + magnitude)) return false;
        }
        return true;
    }

  private:
    std::array<std::array<double, 4>, 6> planes_{};
    bool active_ = false;
};
} // namespace curved
