#pragma once
#include "view/landscape.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace curved {
inline void append_surface_grids(const Terrain &terrain, Landscape &mesh, bool ground_surface) {
    if (!terrain.recipe().layout)
        return;
    const auto &space = terrain.space();
    constexpr auto absent = std::numeric_limits<std::uint32_t>::max();
    for (const auto &grid : terrain.recipe().layout->surface_grids) {
        if (grid.ground_surface != ground_surface)
            continue;
        std::vector<std::uint32_t> vertices(grid.samples.size(), absent);
        std::vector<std::array<double, 3>> coordinates(grid.samples.size());
        std::vector<double> lights(grid.samples.size());
        std::vector<unsigned> uses(grid.samples.size());
        const auto add = [&](unsigned i, unsigned j) {
            const auto id = j * grid.columns + i;
            if (vertices[id] != absent || grid.samples[id] == TerrainSurfaceGrid::missing)
                return vertices[id];
            const double a = grid.a0 + i * grid.da, b = grid.b0 + j * grid.db,
                         depth = grid.depth_origin + (grid.samples[id] & TerrainSurfaceGrid::value_mask) * grid.quantum;
            double east, north, height;
            if (grid.axis == TerrainSurfaceAxis::Height) {
                east = a; north = b; height = depth;
            } else if (grid.axis == TerrainSurfaceAxis::East) {
                east = depth; north = a; height = b;
            } else {
                east = a; north = depth; height = b;
            }
            const auto base = space.from_fermi(east, north);
            if (grid.axis == TerrainSurfaceAxis::Height && (grid.samples[id] & TerrainSurfaceGrid::follow_ground))
                height = terrain.height(base);
            const auto point = space.lift(base, height);
            coordinates[id] = {east, height, north};
            const auto &paint = grid.palette[grid.paint[id]];
            const unsigned axis = static_cast<unsigned>(grid.axis);
            const float code = -1.f - static_cast<unsigned>(paint.finish) * 3.f - axis;
            vertices[id] = static_cast<std::uint32_t>(mesh.points.size());
            mesh.points.push_back(point);
            mesh.materials.push_back({{float(base.x), float(base.z), float(base.t)},
                                      {float(height), .94f, grid.axis == TerrainSurfaceAxis::Height ? .1f : 1.f, 0.f},
                                      {float(grid.pattern_width), float(grid.pattern_height), 0.f},
                                      {paint.color[0], paint.color[1], paint.color[2], code}});
            return vertices[id];
        };
        for (unsigned j = 0; j + 1 < grid.rows; ++j)
            for (unsigned i = 0; i + 1 < grid.columns; ++i) {
                const auto mask = grid.cells[j * (grid.columns - 1) + i];
                if (!mask)
                    continue;
                const std::array ids{add(i, j), add(i + 1, j), add(i + 1, j + 1), add(i, j + 1)};
                const std::array local{j * grid.columns + i, j * grid.columns + i + 1,
                                       (j + 1) * grid.columns + i + 1, (j + 1) * grid.columns + i};
                const auto face = [&](unsigned a, unsigned b, unsigned c) {
                    if (ids[a] == absent || ids[b] == absent || ids[c] == absent)
                        return;
                    const auto &p = coordinates[local[a]], &q = coordinates[local[b]], &r = coordinates[local[c]];
                    std::array<double, 3> u{}, v{};
                    for (int k = 0; k < 3; ++k) { u[k] = q[k] - p[k]; v[k] = r[k] - p[k]; }
                    const std::array n{u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]};
                    const unsigned component = grid.axis == TerrainSurfaceAxis::Height ? 1 :
                                               grid.axis == TerrainSurfaceAxis::East ? 0 : 2;
                    if ((n[component] >= 0.) == grid.positive_normal)
                        mesh.indices.insert(mesh.indices.end(), {ids[a], ids[b], ids[c]});
                    else
                        mesh.indices.insert(mesh.indices.end(), {ids[c], ids[b], ids[a]});
                    const double length = std::hypot(n[0], n[1], n[2]);
                    const double light = .58 + .42 * std::abs((-.3*n[0]+n[1]-.5*n[2]) /
                                                               std::max(1e-12, length * std::sqrt(1.34)));
                    for (const auto corner : {a, b, c}) { lights[local[corner]] += light; ++uses[local[corner]]; }
                };
                if (mask & 1) face(0, 1, 2);
                if (mask & 2) face(0, 2, 3);
                if (mask & 4) face(0, 1, 3);
                if (mask & 8) face(1, 2, 3);
            }
        for (std::size_t i = 0; i < vertices.size(); ++i)
            if (vertices[i] != absent && uses[i])
                mesh.materials[vertices[i]].surface[1] = static_cast<float>(lights[i] / uses[i]);
    }
}
} // namespace curved
