#pragma once
#include "world/terrain.hpp"

namespace curved::stormglass {
// The atlas is square and uses the north span on both axes. Its unused east
// gutters must be cropped before drawing it in the rectangular paper map.
struct PaperMap {
    double west, east, south, north;
    explicit PaperMap(const Terrain &terrain) {
        const auto &strip = *terrain.recipe().layout->strip;
        west = strip.east.front(); east = strip.east.back();
        south = strip.north.front(); north = strip.north.back();
    }
    double aspect() const { return (east - west) / (north - south); }
    std::array<double, 2> project(const h3::Space &space, h3::Vec point) const {
        const auto p = space.fermi(point);
        return {(p[0] - west) / (east - west), (north - p[1]) / (north - south)};
    }
    std::array<double, 2> atlas_u() const {
        const double extent = (north - south) * .5;
        return {.5 + .46 * west / extent, .5 + .46 * east / extent};
    }
};
} // namespace curved::stormglass
