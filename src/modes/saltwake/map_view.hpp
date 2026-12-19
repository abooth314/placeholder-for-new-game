#pragma once
#include "world/terrain.hpp"
#include "modes/saltwake/scale.hpp"
namespace curved::saltwake {
// Observer framing stays on the main island when the visible background grows.
inline constexpr double map_center_north=22.*world_scale,map_half_extent=220.*world_scale;
inline std::array<double,2> map_coordinates(const Terrain &terrain,h3::Vec point) {
    const auto p=terrain.space().fermi(point);
    return {.5+p[0]/(2*map_half_extent),.5-(p[1]-map_center_north)/(2*map_half_extent)};
}
inline std::array<double,2> atlas_uv(const Terrain &terrain,h3::Vec point) {
    const auto p=terrain.overview_coordinates(point);
    // make_terrain_atlas uses .46 of the texture width per chart radius.
    return {.5+.46*p[0],.5+.46*p[1]};
}
inline std::array<std::array<double,2>,2> map_texture_crop(const Terrain &terrain) {
    return {atlas_uv(terrain,terrain.space().from_fermi(-map_half_extent,map_center_north+map_half_extent)),
        atlas_uv(terrain,terrain.space().from_fermi(map_half_extent,map_center_north-map_half_extent))};
}
}
