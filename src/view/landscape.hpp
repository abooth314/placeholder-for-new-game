#pragma once
#include "world/terrain.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace curved {

struct Catalog;
struct PropPlacement;
enum class AuthoredGround { None, Snow, Meadow, Cobblestones, DryTransition, Mineral };

struct GroundMaterial {
    std::array<float, 3> ground;
    std::array<float, 4> surface; // Bed height, light, inclination, crossing offset or water depth.
    std::array<float, 3> gate;   // Metres across, along and from the keep's approach.
    std::array<float, 4> regional{}; // Optional authored color; alpha zero preserves the ordinary shader palette.
};

struct Understory {
    std::string_view model;
    h3::Vec point;
    h3::Frame frame;
    double scale;
};

struct GrassPatch {
    h3::Vec center;
    double radius;
    std::vector<Understory> tufts;
};

struct Landscape {
    std::vector<h3::Vec> points;
    std::vector<GroundMaterial> materials;
    std::vector<std::uint32_t> indices;
    std::vector<Understory> plants;
    std::vector<GrassPatch> grass;
    std::size_t surface_index_count = 0;
    std::size_t water_start = 0;
};

struct TerrainMask {
    int width = 0, height = 0;
    std::array<float, 4> mapping{}; // Fermi origin followed by reciprocal east and north spans.
    std::vector<std::array<std::uint8_t, 4>> texels; // Trail, contact shade, cobbles and soil or dry cover.
};

Landscape make_landscape(const Terrain &terrain, const TerrainMask *mask = nullptr);
TerrainMask make_terrain_mask(const Terrain &terrain, int max_texture_size, const Catalog &catalog,
                              std::span<const PropPlacement> props = {});

} // namespace curved
