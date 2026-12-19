#pragma once
#include "world/terrain.hpp"
#include <string_view>

namespace curved::coppermere {

inline constexpr double curvature_radius = 256;
inline constexpr std::string_view title = "Coppermere";

struct Location {
    double east, north, height;
    // The source-derived chart uses negative Fermi X for authoring east.
    // Its presentation rig uses the corresponding reflected chart basis.
    h3::Vec native(const h3::Space &space) const {
        return space.from_fermi(-east, north, height);
    }
};

struct District {
    const char *name;
    Location flag, yard, pickup;
};

// Survey anchors fitted together in the native metric. Heights share the
// lake datum. The mine is a separate, dry valley below that datum.
inline const LandscapeTable<District,5> districts{"coppermere/controls-landform-hpp/districts"};
inline constexpr std::size_t stable = 0, forge = 1, farm = 2, mill = 3, mine = 4;
inline constexpr std::size_t site_count = districts.size();

struct Camp {
    Location gate, muster, yard, road, bend;
    std::size_t first_site;
};
inline const auto camps = authored_landscape_table("coppermere/authored/landform-hpp/camps", [] { return std::array{
    Camp{{-277.67, 188.78, 46.55}, {-306.03, 196.10, 52.92}, {-288.93, 225.29, 50.98},
         {-253.9, 183.6, 38.1}, {-224.2, 175.2, 25.7}, stable},
    Camp{{288.65, -190.59, 44.85}, {316.81, -196.52, 49.35}, {337.24, -176.77, 51.22},
         {271.1, -187.4, 36.7}, {249.3, -182.0, 27.6}, farm}}; });
inline constexpr std::size_t team_count = camps.size();
inline constexpr int mounts_faction = static_cast<int>(team_count);

inline constexpr double camp_rail_offset = 19.4, camp_rail_length = 4.08;

struct Crossing {
    const char *name;
    const char *visual;
    Location center;
    double yaw, scale;
    bool refit_dry_approach = false;
    double clear_half_width = 7.16;
    // Physical deck extent in the unscaled recipe's longitudinal frame.
    double deck_half_length = 15.;
    constexpr double half_span() const {
        return deck_half_length * scale;
    }
    constexpr double half_width() const {
        return clear_half_width * scale;
    }
};
// Fitted between the two surveyed trail mouths in the native tangent frame.
inline constexpr Crossing stable_crossing{"Stable bridge", "coppermere:bridge", {-199.16, 92.64, 9.95}, -.009, .991, true};
inline const auto crossings = authored_landscape_table("coppermere/authored/landform-hpp/crossings", [] { return std::array{
    Crossing{"North island bridge", "coppermere:island_bridge", {.65, 108.8, 3.6}, .009, 1.12, false, 6.45, 16.15},
    Crossing{"South island bridge", "coppermere:island_bridge", {6.6, -103.1, 3.7}, .211, 1.10, false, 6.45, 16.15},
    stable_crossing,
    Crossing{"Farm bridge", "coppermere:bridge", {195.9, -89.7, 12.1}, .121, 1.04},
}; });
inline constexpr Location mine_gallery{165.3, 133.8, -30.8};
inline constexpr Location mine_cart_bench{151.1, 121.1, -38.7};
struct MineSection {
    const char *visual;
    const char *name;
    double x, z;
    std::array<double, 4> cut;
};
// Offsets from the headhouse in its physical frame. The first gallery reuses
// the entrance shaft. The other three sections stay under the surveyed hillside.
inline constexpr double mine_lower_floor = -2.35;
inline const LandscapeTable<MineSection,4> mine_sections{"coppermere/controls-landform-hpp/mine_sections"};
h3::Vec mine_section_origin(const h3::Space &space, const MineSection &section);
double mine_section_heading(const h3::Space &space, h3::Vec section);
inline const LandscapeTable<Location,6> mine_descent{"coppermere/controls-landform-hpp/mine_descent"};
inline constexpr double mill_floor_pitch = -.145;
inline constexpr Location farm_field{149.8, -123.1, 8.2};
inline constexpr double field_yaw = -.19, field_half_width = 21., field_half_depth = 16., row_spacing = 3.6;
bool in_crop_field(double east, double north);

struct Worksite {
    const char *visual, *name;
    Location center, entrance;
    double half_width, back, front, blend = 4.5, scenery_margin = 0.;
};

inline const auto worksites = authored_landscape_table("coppermere/authored/landform-hpp/worksites", [] { return std::array{
    Worksite{"coppermere:stable", "Stable barn", {-174.68, 140.75, 9.63}, {-182.0, 133.7, 0}, 7.3, 5.2, 9.4, 4.5, 3.2},
    Worksite{"coppermere:forge", "Island forge", {-6.8, -8.3, 20.91}, {-13.4, -14.4, 0}, 12.69, 13.0275, 13.5},
    Worksite{"coppermere:farmhouse", "Farmhouse", {148.1, -145.1, 9.46}, {147.8, -154.6, 0}, 7.052, 6.496, 6.496},
    Worksite{
        "coppermere:mill", "Ridge sawmill", {-172.3, -141.6, 72.06}, {-158.5, -134.7, 0}, 11.2, 7.6, 8.5, 7., 3.5},
    Worksite{"coppermere:mine_portal", "Timbered mine", mine_gallery, {148.6, 127.5, 0}, 7.6, 7.2, 8., 9.},
}; });

// The town halls face their own gates from the surveyed building footprints.
inline const auto camp_halls = authored_landscape_table("coppermere/authored/landform-hpp/camp_halls", [] { return std::array{
    Worksite{"coppermere:watch_hall", "Watch Hall", {-329.23, 196.29, 50.1}, camps[0].gate,
             14.56, 9.558, 13.688, 6.5},
    Worksite{"coppermere:company_den", "Company Den", {325.90, -192.80, 48.3}, camps[1].gate,
             14.56, 12.3304, 13.688, 6.5},
}; });

struct TunnelMouth {
    Location floor;
    double yaw;
};
// Exterior portal centres from the two surveyed rear entrances. Only the
// short, closed recess is recreated. It stays inside this battlefield.
inline const LandscapeTable<TunnelMouth,2> camp_tunnels{"coppermere/controls-landform-hpp/camp_tunnels"};

struct Cascade {
    const char *name, *visual;
    Location pool, toward;
    double scale;
};
// Physical native frames fitted between surveyed exposed pool boundaries.
#include "waterfall_placements.inc"

// Keep the complete tower and foundation in the same recipe's local frame.
inline constexpr double hall_recipe_origin_lift = 3.75;
inline h3::Vec camp_hall_origin(const h3::Space &space, const Worksite &hall) {
    auto origin = hall.center;
    origin.height += hall_recipe_origin_lift;
    return origin.native(space);
}

inline std::array<h3::Vec, 7> camp_perimeter_side(const h3::Space &space, std::size_t team, double side,
                                                h3::Vec gate, double gate_yaw, h3::Vec hall_origin, double hall_yaw) {
    const double shoulder = camp_rail_offset + (team == 0 ? 1.8 : 3.1) * side;
    return {space.offset(gate, side * 16.1, 0., -.65, gate_yaw),
            space.offset(gate, side * shoulder, 0., -8., gate_yaw),
            space.offset(gate, side * (shoulder + .7), 0., -19., gate_yaw),
            space.offset(gate, side * camp_rail_offset, 0., -27., gate_yaw),
            space.offset(hall_origin, side * 18., 0., 12.036, hall_yaw),
            space.offset(hall_origin, side * 18., 0., team == 1 ? -14.10 : -11.328, hall_yaw),
            space.offset(hall_origin, side * 12.88, 0., team == 1 ? -11.79 : -9.0152, hall_yaw)};
}

bool in_camp_hall(const h3::Space &space, h3::Vec ground);

inline constexpr Worksite farm_silo{
    "coppermere:farm_silo", "Grain tower", {194.3, -155.7, 8.0}, {185.8, -153.2, 0}, 4.5, 4.5, 7.7, 3.};
inline constexpr Worksite farm_windpump{
    "coppermere:farm_windpump", "Windpump", {174.8, -119.2, 7.9}, {165.2, -125.1, 0}, 5.4, 4.5, 5.4, 3.};

inline const auto farm_outbuildings = authored_landscape_table("coppermere/authored/landform-hpp/farm_outbuildings", [] { return std::array{farm_silo, farm_windpump}; });

MapRecipe field_recipe(bool grass_blades = true);
struct HeightAudit {
    double bank, road_field, crossing, workpads, objectives, camps, foundations, details, water, final;
};
// Read-only trace of the same height policy used by field_recipe.
HeightAudit inspect_height(double native_east, double north);
double worksite_heading(const h3::Space &space, const Worksite &site);
std::string_view field_area(double east, double north);

} // namespace curved::coppermere
