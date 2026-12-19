#pragma once
#include "modes/cinderlock/landform.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace curved::cinderlock {
namespace passage_surface {
using Vertex = std::array<double, 3>; // east, north, height

struct Passage {
    Station start;
    double de, dn, length, from, to;
    std::array<double, 2> east, north, height;
};

inline bool overlaps_air(const Passage &passage, const std::array<Vertex, 3> &triangle) {
    // Clip in a small local Fermi box around the traversable air. The band is
    // deliberately below the separately supported upper starting shelf and
    // above the lower floor; natural roof and bank surfaces remain authored.
    std::array<Vertex, 12> polygon{}, next{};
    std::size_t count = 3;
    for (std::size_t i = 0; i < count; ++i) {
        const auto &p = triangle[i];
        const double e = p[0] - passage.start[0], n = p[1] - passage.start[1],
                     along = (e * passage.de + n * passage.dn) / passage.length,
                     across = (e * passage.dn - n * passage.de) / passage.length,
                     floor = std::lerp(passage.from, passage.to, along / passage.length);
        polygon[i] = {along, across, p[2] - floor};
    }
    const std::array lower{0., -3.6, .35}, upper{passage.length, 3.6, 5.8};
    for (std::size_t axis = 0; axis < 3; ++axis)
        for (int side : {0, 1}) {
            if (count < 3) return false;
            const auto signed_distance = [&](const Vertex &p) {
                return side ? upper[axis] - p[axis] : p[axis] - lower[axis];
            };
            std::size_t size = 0;
            auto previous = polygon[count - 1];
            double previous_distance = signed_distance(previous);
            for (std::size_t i = 0; i < count; ++i) {
                const auto current = polygon[i];
                const double distance = signed_distance(current);
                if ((distance >= 0.) != (previous_distance >= 0.)) {
                    const double t = previous_distance / (previous_distance - distance);
                    Vertex crossing{};
                    for (std::size_t k = 0; k < 3; ++k) crossing[k] = std::lerp(previous[k], current[k], t);
                    next[size++] = crossing;
                }
                if (distance >= 0.) next[size++] = current;
                previous = current;
                previous_distance = distance;
            }
            polygon = next;
            count = size;
        }
    if (count < 3) return false;
    // Ignore a face merely touching a box edge; it does not block its air.
    const auto &a = polygon[0];
    for (std::size_t i = 1; i + 1 < count; ++i) {
        const auto &b = polygon[i], &c = polygon[i + 1];
        const double ux = b[0]-a[0], uy = b[1]-a[1], uz = b[2]-a[2],
                     vx = c[0]-a[0], vy = c[1]-a[1], vz = c[2]-a[2];
        if (std::hypot(uy*vz-uz*vy, uz*vx-ux*vz, ux*vy-uy*vx) > 1e-6) return true;
    }
    return false;
}

struct Prepared {
    std::vector<std::vector<std::uint8_t>> owned_cells;
    std::vector<TerrainSurfaceGrid> grids;
};

inline Prepared clip_passage_air(std::vector<TerrainSurfaceGrid> grids) {
    std::array<Passage, 4> passages{};
    for (std::size_t i = 0; i < passages.size(); ++i) {
        const auto &route = covered_routes[i];
        const auto a = source_station(route.entrance[0], route.entrance[1]),
                   b = source_station(route.exit[0], route.exit[1]);
        const double de = b[0]-a[0], dn = b[1]-a[1];
        passages[i] = {a, de, dn, std::hypot(de,dn), source_height(route.entrance[2]),
                       source_height(route.exit[2]), {std::min(a[0],b[0])-3.6, std::max(a[0],b[0])+3.6},
                       {std::min(a[1],b[1])-3.6, std::max(a[1],b[1])+3.6},
                       {std::min(source_height(route.entrance[2]),source_height(route.exit[2]))+.35,
                        std::max(source_height(route.entrance[2]),source_height(route.exit[2]))+5.8}};
    }
    Prepared result;
    result.grids = std::move(grids);
    for (auto &grid : result.grids) {
        std::vector<std::uint8_t> replacement;
        const auto range = [](const std::array<double, 2> &bounds, double origin, double step, unsigned size) {
            const double a = (bounds[0]-origin)/step, b = (bounds[1]-origin)/step;
            return std::array{std::clamp(int(std::floor(std::min(a,b)))-1, 0, int(size)-1),
                              std::clamp(int(std::ceil(std::max(a,b)))+1, 0, int(size)-1)};
        };
        for (const auto &passage : passages) {
            const auto aa = grid.axis == TerrainSurfaceAxis::East ? passage.north : passage.east;
            const auto bb = grid.axis == TerrainSurfaceAxis::Height ? passage.north : passage.height;
            const auto outside = [](const auto &bounds, double origin, double step, unsigned size) {
                const double end = origin + (size-1)*step;
                return bounds[1] < std::min(origin,end) || bounds[0] > std::max(origin,end);
            };
            if (outside(aa,grid.a0,grid.da,grid.columns) || outside(bb,grid.b0,grid.db,grid.rows)) continue;
            const auto ir = range(aa,grid.a0,grid.da,grid.columns), jr = range(bb,grid.b0,grid.db,grid.rows);
            for (int j=jr[0]; j<jr[1]; ++j) for (int i=ir[0]; i<ir[1]; ++i) {
                const auto id = std::size_t(j)*(grid.columns-1)+i;
                auto mask = replacement.empty() ? grid.cells[id] : replacement[id];
                if (!mask) continue;
                const auto point = [&](int x, int y) -> std::optional<Vertex> {
                    const auto sample = grid.samples[std::size_t(y)*grid.columns+x];
                    if (sample == TerrainSurfaceGrid::missing) return {};
                    const double a = grid.a0+x*grid.da, b = grid.b0+y*grid.db,
                                 depth = grid.depth_origin+(sample & TerrainSurfaceGrid::value_mask)*grid.quantum;
                    if (grid.axis == TerrainSurfaceAxis::East) return Vertex{depth,a,b};
                    if (grid.axis == TerrainSurfaceAxis::North) return Vertex{a,depth,b};
                    return Vertex{a,b,(sample & TerrainSurfaceGrid::follow_ground)
                                         ? sampled_terrain_height(a,b) : depth};
                };
                const std::array vertices{point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)};
                const auto clear = [&](unsigned bit, unsigned a, unsigned b, unsigned c) {
                    if ((mask & bit) && vertices[a] && vertices[b] && vertices[c] &&
                        overlaps_air(passage, {*vertices[a],*vertices[b],*vertices[c]}))
                        mask &= static_cast<std::uint8_t>(~bit);
                };
                clear(1,0,1,2); clear(2,0,2,3); clear(4,0,1,3); clear(8,1,2,3);
                const auto original = replacement.empty() ? grid.cells[id] : replacement[id];
                if (mask != original) {
                    if (replacement.empty()) replacement.assign(grid.cells.begin(),grid.cells.end());
                    replacement[id] = mask;
                }
            }
        }
        if (!replacement.empty()) {
            result.owned_cells.push_back(std::move(replacement));
            grid.cells = result.owned_cells.back();
        }
    }
    return result;
}
} // namespace passage_surface
} // namespace curved::cinderlock
