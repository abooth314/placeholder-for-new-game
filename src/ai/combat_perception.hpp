#pragma once
#include "math/hyperbolic.hpp"
#include <array>
#include <complex>
#include <numbers>

namespace curved::combat_ai {
// Battleground awareness uses ground distance; height remains a separate bound.
inline constexpr double max_search_radius = 500., max_search_height = 60.;
inline constexpr unsigned search_values = 8, search_interval_ticks = 30;
using SearchControls = std::array<float, search_values>;
inline constexpr SearchControls default_search_controls{0, 0, 1, 0, 1, 0, -1, 1};

struct SearchVolume {
    double min_radius = 0, max_radius = max_search_radius;
    double near_half_width = std::numbers::pi, far_half_width = std::numbers::pi;
    std::complex<double> direction{1, 0};
    double min_height = -max_search_height, max_height = max_search_height;
    bool farthest_first = false, highest_first = false;
};

struct SearchGeometry {
    SearchVolume volume;
    h3::Vec origin{}, ground{}, near_left{}, near_right{}, far_left{}, far_right{};
    h3::Frame frame{};
    double yaw = 0, origin_height = 0;
    std::array<double, 3> side_plane{};
};

SearchVolume decode_search_controls(const SearchControls &controls, const SearchVolume &previous = {});
SearchGeometry prepare_search_geometry(const h3::Space &space, h3::Vec origin, double body_yaw, SearchVolume volume);
bool search_contains(const h3::Space &space, const SearchGeometry &search, h3::Vec point);
SearchControls encode_search_volume(const SearchVolume &volume);
// Larger scores are admitted first. Height can trade at most 5 m of radial
// priority, reduced to 5% of the span for a narrow search annulus.
double search_candidate_priority(const SearchVolume &, double ground_distance, double relative_height);
} // namespace curved::combat_ai
