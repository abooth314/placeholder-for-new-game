#pragma once
#include "world/terrain.hpp"
namespace curved::cinderlock {
std::optional<double> measured_floor(double east, double north);
std::vector<TerrainSurfaceGrid> terrain_surface_grids();
} // namespace curved::cinderlock
