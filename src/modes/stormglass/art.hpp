#pragma once
#include "modes/stormglass/landform.hpp"
#include "world/objects.hpp"

namespace curved::stormglass {

struct PlacementFrame {
    h3::Vec origin;
    double yaw;
    h3::Vec point(const h3::Space &space, double x, double y, double z) const;
};

struct Bridge {
    PlacementFrame pose;
    double half_length, pitch;
    h3::Vec deck(const h3::Space &space, double along, double across = 0.) const;
};

void author_catalog_art(Catalog &catalog);
void author_field_props(Catalog &catalog);
void author_reference_props(Catalog &catalog);
Bridge author_span(Catalog &catalog, const Terrain &terrain, const SpanPlan &plan, int style);

// Route stations in local physical metres. Supports and tests use these at
// the bottom, landings and top of each accessible flight.
inline constexpr double building_recipe_scale = 2.5, mage_center = 19.821;
inline constexpr std::array archive_walk{
    std::array{0., .13, 9.5}, std::array{0., .13, 13.4}, std::array{-4., .13, 13.4},
    std::array{-4., 7.20, 26.3}, std::array{-4., 7.20, 27.0}, std::array{4., 7.20, 27.0},
    std::array{4., 7.20, 26.3}, std::array{4., 14.27, 13.4}, std::array{4., 14.27, 12.7},
    std::array{-4., 14.27, 12.7}, std::array{-4., 14.27, 13.4}, std::array{-4., 21.38, 26.3},
    std::array{-4., 21.38, 27.0}, std::array{0., 21.38, 27.0}, std::array{1., 21.38, 19.},
};
inline constexpr std::array ruins_walk{std::array{0.,1.82,-6.},std::array{0.,1.82,-3.},std::array{0.,1.82,2.}};
inline constexpr std::array wreck_walk{std::array{-5.,0.,-8.},std::array{0.,0.,-8.}};
inline constexpr double launch_floor = 3.65, launch_lip = 14.5;

} // namespace curved::stormglass
