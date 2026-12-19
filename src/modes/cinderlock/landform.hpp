#pragma once
#include "world/terrain.hpp"
#include <numbers>

namespace curved::cinderlock {
namespace survey {
struct Point {
    double east, north, height;
};
} // namespace survey
using Station = std::array<double, 2>; // Fermi parameters, not physical displacement.
inline constexpr char title[] = "Cinderlock Works";
inline constexpr char session_id[] = "cinderlock:works";
inline constexpr double curvature = 1024., source_scale = .9144;
inline constexpr std::array source_origin{747.776062, 195.43924, 319.54398};
constexpr Station source_station(double x, double y) {
    // Source north is negative native chart-v, preserving full XYZ chirality
    // in the engine's east/up/chart-v spatial basis.
    return {(source_origin[1] - y) * source_scale, (source_origin[0] - x) * source_scale};
}
constexpr double source_height(double z) {
    return (z - source_origin[2]) * source_scale;
}
// Current UiMapAssignment 42359 (+ ten matching WMO rows), UI projection only.
// Source north points toward negative chart-v; these are signed coordinates.
inline constexpr Station ui_southwest = source_station(425.582855, 715.252991),
                         ui_northeast = source_station(1035.920166, -200.253006);
constexpr Station source_ui_uv(Station site) {
    return {(site[0] - ui_southwest[0]) / (ui_northeast[0] - ui_southwest[0]),
            (ui_northeast[1] - site[1]) / (ui_northeast[1] - ui_southwest[1])};
}
struct BridgeDeck {
    std::array<survey::Point, 2> ends;
    double width;
};
#include "modes/cinderlock/fidelity_bridges.inc"
inline const auto starts = authored_landscape_table("cinderlock/authored/landform-hpp/starts", [] { return std::array{source_station(851.574646, 135.140625),
                                   source_station(630.170166, 230.173615)}; });
inline const LandscapeTable<double,2> historical_facing_degrees{"cinderlock/controls-landform-hpp/historical_facing_degrees"};
inline const LandscapeTable<double,2> gates_yaw{"cinderlock/controls-landform-hpp/gates_yaw"};
inline const auto depots = authored_landscape_table("cinderlock/authored/landform-hpp/depots", [] { return std::array{
    source_station(777.451417, 501.46701), source_station(897.053833, 24.720486),
    source_station(615.289917, 79.446182), source_station(564.710083, 337.223969)}; });
inline constexpr std::array depot_names{"Troll depot", "Crystal depot", "Lava depot", "Waterfall depot"};
inline const auto switches = authored_landscape_table("cinderlock/authored/landform-hpp/switches", [] { return std::array{source_station(845.557312, 307.552094),
                                     source_station(715.642395, 100.164932)}; });
inline constexpr std::array switch_names{"Northern points", "Eastern points"};
inline const auto pickup_sites = authored_landscape_table("cinderlock/authored/landform-hpp/pickup_sites", [] { return std::array{
    source_station(789.708313, 282.326385), source_station(810.185791, 36.40625),
    source_station(613.90625, 119.427094), source_station(539.092041, 397.322906)}; });
inline constexpr Station pool_center = source_station(872., 391.), sump_center = source_station(823., 384.);
inline constexpr Station lava_center = source_station(564., 92.), waterfall_site = source_station(540., 390.);
inline constexpr double water_plane = source_height(335.0495994), bridge_elevation = source_height(350.);
inline constexpr double slag_plane = source_height(290.111786);
// Eight reference-framing anchors. They do not define a fabricated octagonal boundary.
inline const auto rim = authored_landscape_table("cinderlock/authored/landform-hpp/rim", [] { return std::array{source_station(1016., 315.), source_station(936., -8.),
                                source_station(793., 23.),   source_station(543., 53.),
                                source_station(487., 370.),  source_station(735., 556.),
                                source_station(837., 562.),  source_station(1060., 505.)}; });
struct FloorProfile {
    Station a, b;
    double from, to, width;
    bool bridge = false;
    bool landscape_valid() const {
        return width>0&&width<=64&&std::abs(a[0])<=2048&&std::abs(a[1])<=2048&&
               std::abs(b[0])<=2048&&std::abs(b[1])<=2048&&std::abs(from)<=512&&std::abs(to)<=512;
    }
};
struct CoveredRoute {
    std::array<double, 3> entrance, exit;
};
inline const LandscapeTable<CoveredRoute,4> covered_routes{"cinderlock/controls-landform-hpp/covered_routes"};
std::span<const FloorProfile> floor_profiles();
// The authored field is also used to resolve follow-ground presentation grids.
double sampled_terrain_height(double east, double north);
double survey_floor(double east, double north);
double survey_ceiling(double east, double north);
bool surveyed_floor(double east, double north);
double liquid_surface(double east, double north);
int liquid_kind(double east, double north);
std::optional<double> bridge_height(double east, double north, double reach = 3.7);
MapRecipe field_recipe();
bool in_slag(Station point);
double heading(const h3::Space &space, h3::Vec from, h3::Vec toward);
// Convert source X-north/Y-west bearing into the physical local native frame.
double source_heading(const h3::Space &space, Station site, double source_radians);
inline h3::Vec ground(const Terrain &terrain, Station station) {
    return terrain.surface(terrain.space().from_fermi(station[0], station[1]));
}
} // namespace curved::cinderlock
