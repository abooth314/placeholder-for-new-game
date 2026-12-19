#pragma once
#include "world/terrain.hpp"
#include <numbers>
#include <span>
#include <string_view>

namespace curved::gulch {

inline constexpr std::string_view title = "Timberline Gulch";
inline constexpr double curvature_radius = 256.;
inline constexpr double reference_flag_span = 572.5614;
inline constexpr double run_speed = 7 * .9144;
inline constexpr double half_width = 228., half_length = 354.;
inline constexpr int team_count = 2;

struct Site {
    double west, north, height;
    h3::Vec native(const h3::Space &space) const {
        return space.from_fermi(west, north, height);
    }
};

enum class Lane { Tunnel, Ramp, Graveyard };
enum class Supply { Speed, Restoration, Fury };
inline constexpr unsigned landscape_enum_limit(std::type_identity<Supply>) { return 2; }

struct HallSite {
    double across, rise, along;
};

// Local physical metres shared by the two hall recipes. Positive along
// points toward midfield and positive across toward the tunnel's side exit.
namespace hall {
inline constexpr double floor = .17, connector_floor = 4.1, roof_floor = 8.;
inline constexpr HallSite recipe_origin{-4., 0., 4.25};
inline constexpr HallSite tunnel_gate{0., floor, 8.1};
inline constexpr HallSite lobby_gate{-23.35, floor, 1.4};
inline constexpr HallSite lobby_door{-14.25, floor, 1.4};
inline constexpr HallSite ramp_foot{-18.7, floor, 4.05};
inline constexpr HallSite ramp_barrier{-18.7, .79, 5.35};
inline constexpr HallSite connector_gate{-18.7, connector_floor, 18.95};
inline constexpr HallSite connector_turn{-18.7, connector_floor, 14.35};
inline constexpr HallSite connector_door{5.15, connector_floor, 14.35};
inline constexpr double balcony_edge = 6.72;
inline constexpr HallSite balcony{8.35, connector_floor, 7.8};
inline constexpr HallSite roof_entry{15.3, roof_floor, 16.95};
inline constexpr HallSite roof{7., roof_floor, 18.};
inline constexpr HallSite window_room{8.35, floor, 12.};
} // namespace hall

struct Base {
    Site flag, hall, yard;
    double yaw;
    const char *hall_name;
};
inline const auto bases = authored_landscape_table("gulch/authored/landform-hpp/bases", [] { return std::array{
    Base{{0, 283.14, 47.39}, {0, 271.5, 47.39}, {81.951, 168.662, 25.924}, std::numbers::pi, "Moonwood Hold"},
    Base{{0, -283.14, 41.52}, {0, -271.5, 41.52}, {-63.126, -158.879, 26.149}, 0., "Embermill"}}; });
inline constexpr double tunnel_branch_station = 225.6;
inline const LandscapeTable<std::size_t,2> tunnel_mouth_legs{"gulch/controls-landform-hpp/tunnel_mouth_legs"};
inline const LandscapeTable<double,2> tunnel_floor_pitch{"gulch/controls-landform-hpp/tunnel_floor_pitch"};
inline constexpr double tunnel_fence_depth = 14.;
inline constexpr std::size_t ramp_entry_leg = 12;
inline constexpr Site mill_yard{-48.61, -263.08, 39.93};
inline constexpr std::size_t ramp_crossing_leg = 4;
inline const auto ramp_crossings = authored_landscape_table("gulch/authored/landform-hpp/ramp_crossings", [] { return std::array{
    Site{-3.5, 200., bases[0].hall.height + hall::connector_floor - .09},
    Site{6.2, -201., bases[1].hall.height + hall::connector_floor - .09}}; });
inline const auto speed_room_entries = authored_landscape_table("gulch/authored/landform-hpp/speed_room_entries", [] { return std::array{Site{-3.43, 199.5, 38.92}, Site{6.55, -199.5, 32.58}}; });

struct SupplySite {
    Site point;
    Supply type;
    int team;
    bool landscape_valid() const { return team>=0&&team<team_count; }
};
inline const auto supplies = authored_landscape_table("gulch/authored/landform-hpp/supplies", [] { return std::array{SupplySite{speed_room_entries[0], Supply::Speed, 0},
                                     SupplySite{speed_room_entries[1], Supply::Speed, 1},
                                     SupplySite{{78.7, 86.5, 12.1}, Supply::Restoration, 0},
                                     SupplySite{{-87., -112.8, 15.1}, Supply::Restoration, 1},
                                     SupplySite{{-78.4, 77.2, 13.5}, Supply::Fury, 0},
                                     SupplySite{{99.5, -72.6, 6.3}, Supply::Fury, 1}}; });

std::span<const Site> approach(int team, Lane lane);
ExcavationPlacement tunnel_cut(int team);
std::vector<ExcavationPlacement> covered_tunnel_cuts();
std::vector<Site> tunnel_floor_route(int team);
double speed_room_yaw(int team, const h3::Space &space);
h3::Vec speed_room_pickup(int team, const h3::Space &space);
std::span<const Site> roof_approach(int team);
Site moon_roof_marker_site();
std::span<const Site> forecourt_rise(int team);
std::span<const Site> graveyard_exit(int team);
std::span<const Site> graveyard_return(int team);
MapRecipe field_recipe();
// Complete continuous recipe for index parity checks.
double reference_height(double west,double north);
double trail_at(double west, double north);

} // namespace curved::gulch
