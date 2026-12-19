#pragma once
#include <vector>

namespace curved {
class Terrain;
// Rasterize the native overview chart into a square RGBA image.
std::vector<unsigned char> make_terrain_atlas(const Terrain &terrain, int size);
}
