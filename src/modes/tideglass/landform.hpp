#pragma once
#include "world/terrain.hpp"
#include <array>
#include <cstddef>
#include <numbers>

namespace curved::tideglass {
inline constexpr char title[] = "Tideglass Reach";
inline constexpr char scenario_id[] = "tideglass:reach";
inline constexpr double curvature = 256, source_scale = .72;
struct Site { double east, north; };
constexpr Site from_source(double north, double west) { return {(1100-west)*source_scale,(north-1120)*source_scale}; }
// Convert an authoring-chart bearing into the native transported tangent frame.
double fitted_heading(Site site,double chart_bearing,double height=0.);
struct District { const char *name, *key; Site post, yard, supply; double grade; };
inline const auto districts = authored_landscape_table("tideglass/authored/landform-hpp/districts", [] { return std::array{
    District{"Lighthouse", "windlight", from_source(1057.79,1278.285), from_source(1034.82,1335.58), from_source(1063.57,1313.42), 3.62828*.72},
    District{"Waterworks", "sluice", from_source(980.0446,948.7411), from_source(887.578,937.337), from_source(961.83,977.03), 13.1715*.72},
    District{"Mines", "vaultworks", from_source(1251.01,958.2685), from_source(1252.23,836.547), from_source(1193.09,1017.46), 6.11096*.72},
}; });
inline constexpr std::size_t site_count=3, team_count=2;
struct Camp { const char *name; Site gate; double yaw, grade; };
inline const auto camps = authored_landscape_table("tideglass/authored/landform-hpp/camps", [] { return std::array{
    Camp{"Keelward Stronghold",from_source(918.16,1336.75),-.20,27.6449*.72},
    Camp{"Kilnward Landing",from_source(1396.15,977.014),std::numbers::pi,7.43169*.72},
}; });
struct Crossing { const char *name; Site center; double yaw, grade, half_span; };
inline const auto crossings = authored_landscape_table("tideglass/authored/crossings", [] { return std::array{
    Crossing{"Waterworks west bridge",from_source(960.16,1033.14),fitted_heading(from_source(960.16,1033.14),-2.0943951),10.30,14.5},
    Crossing{"Waterworks north bridge",from_source(1020.06,975.95),fitted_heading(from_source(1020.06,975.95),.7330383),10.12,14.5},
}; });
inline constexpr Site gallery=from_source(1284.29069,872.08366), loft=from_source(1063.04069,1312.73503), spill_pool=from_source(840,850);
inline constexpr double gallery_grade=13.1293*.72, gallery_floor=-2.6;
inline const auto rim_sites = authored_landscape_table("tideglass/authored/landform-hpp/rim_sites", [] { return std::array<Site,8>{
    from_source(1213,1358),from_source(1550,1040),from_source(1410,835),from_source(1270,815),
    from_source(840,850),from_source(880,960),from_source(870,1390),from_source(1038,1378)}; });
double surveyed_elevation(double east,double north);
double elevation(double east,double north);
double trail(double east,double north);
double water_region(double east,double north);
double water_level(double east,double north);
bool inside(double east,double north);
MapRecipe terrain_recipe();
} // namespace curved::tideglass
