#pragma once
#include "world/terrain.hpp"
#include <span>
#include <string_view>

namespace curved::valley {

inline constexpr double curvature_radius = 256.;
inline constexpr double north_limit = 1060., east_limit = 320.;
inline constexpr double frostbrook_floor = 3.85;
inline const LandscapeTable<double,2> frostbrook_fords{"valley/controls-landform-hpp/frostbrook_fords"};
inline constexpr double frostbrook_tower_north = 52., frostbrook_tower_offset = 42., frostbrook_tower_flag_offset = 32.;
inline constexpr double frostbrook_farm_north = 56., frostbrook_farm_offset = 13.;
inline constexpr double forward_graveyard_north = 70., forward_graveyard_offset = 48.;
inline constexpr double frostbrook_culvert_north = -6.65;
inline constexpr double frostbrook_culvert_half_length = 3.82;
inline constexpr double starting_cave_north = 278., starting_cave_offset = 58.;

// Adapted from the retained AreaPOI markers relative to the two reconstructed
// general positions. These are gameplay terraces, not surveyed mine entrances.
struct MineTerrace {
    double east, north, flag_east, height;
};
inline constexpr std::array mine_terraces{
    MineTerrace{290., 1016., 278., 57.4},
    MineTerrace{-11., -565., -30., 39.0},
};

double station_north(double station);
double road_center(double north);
ExcavationPlacement starting_cave(int team);
double frostbrook_channel_north(double east);
double frostbrook_ford_east(double ford, double north);
// East/north knots in the Fermi chart. The crossings feed separate tower and graveyard trails.
using FrostbrookTrail = std::array<std::array<double, 2>, 3>;
const std::array<FrostbrookTrail, 4> &frostbrook_approaches();
constexpr std::array<double, 2> shelf_trail_stations(bool east_bank) {
    return east_bank ? std::array{108., 296.} : std::array{623., 856.};
}
std::optional<double> shelf_trail_offset(double north, bool east_bank);

enum class Landmark { Postern, WinterCamp, FrostglassGrotto, MirrorTarn, StonewakeRuins, Watergate };

struct PassageKnot {
    double north, east, height;
};

struct Passage {
    Landmark landmark;
    std::string_view name;
    std::span<const PassageKnot> knots;
    double station, half_width, terrace_width, terrace_depth;
    double landmark_offset = 0.;
};

struct PassageSection {
    double east, height, east_per_north;
};

inline const LandscapeTable<double,2> mirror_tarn{"valley/controls-landform-hpp/mirror_tarn"};
std::span<const Passage> passages();
PassageSection passage_section(const Passage &passage, double north);
MapRecipe pass_recipe();

} // namespace curved::valley
