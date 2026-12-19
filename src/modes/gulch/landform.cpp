#include "modes/gulch/landform.hpp"
#include "modes/gulch/height_coverage.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved::gulch {
namespace {

// Numeric Retail controls. Walked grades reconstruct the native routes hidden
// beneath structures and hills; source terrain samples do not own those floors.
#include "modes/gulch/relief.inc"
struct LiquidCell { int col, row; double level; };
#include "modes/gulch/liquid.inc"

const LiquidCell *liquid_cell(double west, double north) {
    if (north < -31. || north > 22. || west < -145. || west > 111.)
        return nullptr;
    const double a = north / source_north_scale, b = west / .9144;
    const double x = source_mid_x + a * source_nx - b * source_ny;
    const double y = source_mid_y + a * source_ny + b * source_nx;
    const int col = static_cast<int>(std::floor((1600.*32./3. - y) * 24./100.));
    const int row = static_cast<int>(std::floor((1600.*32./3. - x) * 24./100.));
    for (const auto &cell : liquid_cells)
        if (cell.col == col && cell.row == row)
            return &cell;
    return nullptr;
}

static const LandscapeTable<Site,7> north_tunnel{"gulch/controls-landform-cpp/north_tunnel"};
static const LandscapeTable<Site,8> south_tunnel{"gulch/controls-landform-cpp/south_tunnel"};
static const LandscapeTable<Site,2> tunnel_thresholds{"gulch/controls-landform-cpp/tunnel_thresholds"};
// The tunnel side exits lead around the rock shoulder to the side of each
// roof. These paths are independent of the lobby and its upper connector.
static const auto north_roof = authored_landscape_table("gulch/authored/landform-cpp/north_roof", [] { return std::array{
    Site{-1.62, tunnel_branch_station, 42.76}, Site{-9.5, 225.5, 42.76}, Site{-16.5, 222.8, 43.5},
    Site{-25.5, 225.9, 45.65}, Site{-32.8, 235.2, 48.75}, Site{-33.4, 244.4, 51.42},
    Site{-26.6, 252.4, 54.25}, Site{-19.9, 254.95, 55.50}, Site{-14.5, 254.95, 55.61}}; });
static const auto south_roof = authored_landscape_table("gulch/authored/landform-cpp/south_roof", [] { return std::array{
    Site{5.21, -tunnel_branch_station, 36.82}, Site{13., -225.4, 36.82}, Site{21.6, -222.8, 37.8},
    Site{31.1, -226.3, 40.25}, Site{36.5, -235.5, 43.65}, Site{34.4, -245.1, 46.05},
    Site{26.2, -251.4, 48.6}, Site{19.9, -254.95, 49.64}, Site{14.5, -254.95, 49.70}}; });
static const auto north_ramp = authored_landscape_table("gulch/authored/landform-cpp/north_ramp", [] { return std::array{
    Site{18.25, 252.10, 51.65}, Site{18.7, 241.2, 51.55}, Site{16.0, 228.1, 51.45}, Site{14.2, 214, 51.42},
    Site{9.1, 201, ramp_crossings[0].height}, Site{-16.1, 199, ramp_crossings[0].height},
    Site{-26, 196, 49.2}, Site{-31, 188, 46.4},
    Site{-41, 180, 43.2}, Site{-48, 168, 40.4}, Site{-48, 155, 35.8}, Site{-44.3, 142, 30.0},
    Site{-37.5, 132, 25.9}, Site{-27.5, 121, 23.5}, Site{-47, 106, 21.0}, Site{-74, 96, 17.1},
    Site{-91, 81, 14.6}, Site{-87, 70, 14.6}, Site{-65, 61, 14.9}}; });
static const auto south_ramp = authored_landscape_table("gulch/authored/landform-cpp/south_ramp", [] { return std::array{
    Site{-18.25, -252.10, 45.76}, Site{-18.7, -241.2, 45.69}, Site{-15, -226.0, 45.59}, Site{-12, -211, 45.58},
    Site{-6.4, -201, ramp_crossings[1].height}, Site{18.8, -201, ramp_crossings[1].height},
    Site{38.5, -202, 44.65}, Site{52.5, -194, 41.95},
    Site{63.5, -180, 39.6}, Site{66., -166, 35.2}, Site{65.4, -154.9, 31.1}, Site{62.04, -142.03, 25.4},
    // Match the Moonwood gate and the turn at its foot in the tunnel mouth's local frame.
    Site{55.53, -131.98, 19.85}, Site{45.89, -120.8, 17.45}, Site{67.5, -110., 12.5}, Site{95, -84, 8.0},
    Site{107, -72.6, 6.8}, Site{100, -64, 6.7}, Site{86, -52, 6.2}, Site{70, -44, 5.4}}; });
static const LandscapeTable<Site,6> north_forecourt{"gulch/controls-landform-cpp/north_forecourt"};
static const LandscapeTable<Site,6> south_forecourt{"gulch/controls-landform-cpp/south_forecourt"};
static const auto north_yard = authored_landscape_table("gulch/authored/landform-cpp/north_yard", [] { return std::array{
    Site{26.2, 270.1, 47.39}, Site{29.3, 252, 47.3}, Site{35.5, 234, 41.2}, Site{46, 218, 35.0},
    Site{60, 200, 31.0}, Site{74, 184, 28.2}, bases[0].yard, Site{88, 154, 23.0},
    Site{86, 138, 19.2}, Site{79, 118, 16.4}, Site{71, 89, 12.4}, Site{65, 65, 13.4}}; });
static const auto south_yard = authored_landscape_table("gulch/authored/landform-cpp/south_yard", [] { return std::array{Site{-26.2, -270.1, 41.52}, Site{-29.2, -252, 41.45}, Site{-35, -230, 39.8},
                                Site{-50, -200, 31.5}, bases[1].yard, Site{-69, -146, 23.8},
                                Site{-76, -129, 19.5}, Site{-81, -112, 15.8}, Site{-81, -99, 14.2},
                                Site{-79, -85, 12.2}}; });
const auto midfield = authored_landscape_table("gulch/authored/midfield", [] { return std::array{north_tunnel.back(), Site{-19, 69, 15.5}, Site{-34, 44, 12.6},
                              Site{-17, 18, 9.9},  Site{4, -7, 7.4},    Site{25, -28, 5.8},
                              Site{27, -59, 6.6},  Site{10, -82, 12.0}, south_tunnel.back()}; });
const auto north_entrance_fork = authored_landscape_table("gulch/authored/north_entrance_fork", [] { return std::array{
    north_tunnel[5], Site{-12., 115, 23.1}, north_ramp[ramp_entry_leg + 1],
    Site{-47.0, 103., 20.4}, Site{-61., 87., 16.5}, supplies[4].point}; });
const auto south_entrance_fork = authored_landscape_table("gulch/authored/south_entrance_fork", [] { return std::array{
    south_tunnel.back(), Site{28., -108., 17.0}, south_ramp[ramp_entry_leg + 1],
    south_ramp[ramp_entry_leg + 2], south_ramp[ramp_entry_leg + 3], supplies[5].point}; });
static const auto west_track = authored_landscape_table("gulch/authored/landform-cpp/west_track", [] { return std::array{north_yard.back(), Site{53, 38, 11.0},  Site{70, 20, 8.7},
                                Site{97, -9, 6.8}, Site{105, -34, 7.3}, supplies[5].point}; });
static const auto east_track = authored_landscape_table("gulch/authored/landform-cpp/east_track", [] { return std::array{north_ramp.back(),   Site{-69, 26, 9.2},   Site{-83, 3, 10.1},
                                Site{-74, -37, 9.8}, Site{-89, -71, 12.2}, south_yard.back()}; });

struct Shoulder {
    Site center;
    double width, length, blend;
};
static const LandscapeTable<Shoulder,4> shoulders{"gulch/controls-landform-cpp/shoulders"};

// Accepted source-fitted camp centres, at their pre-pass native ground heights.
// These small native adaptations do not include the omitted ramp-side tent.
static const LandscapeTable<Site,5> camp_pads{"gulch/controls-landform-cpp/camp_pads"};

double smooth(double low, double high, double value) {
    const double t = std::clamp((value - low) / (high - low), 0., 1.);
    return t * t * (3 - 2 * t);
}

double slope(double before, double after) {
    return before * after <= 0. ? 0. : 2. * before * after / (before + after);
}

double interpolate(double a, double b, double c, double d, double t) {
    const double delta = c - b;
    return std::lerp(b, c, t * t * (3 - 2 * t)) +
           t * (1 - t) * ((1 - t) * slope(b - a, delta) - t * slope(delta, d - c));
}

double survey_relief(double west, double north, std::span<const std::array<double,relief_width>> samples) {
    const int rows = int(samples.size());
    const double x = std::clamp((west - relief_west_origin) / relief_step, 0., relief_width - 1.);
    const double z = std::clamp((north - relief_north_origin) / relief_step, 0., rows - 1.);
    const int col = static_cast<int>(x), row = static_cast<int>(z);
    const auto across = [&](int r) {
        const auto &line = samples[std::clamp(r, 0, rows - 1)];
        const auto at = [&](int c) { return line[std::clamp(c, 0, relief_width - 1)]; };
        return interpolate(at(col - 1), at(col), at(col + 1), at(col + 2), x - col);
    };
    return interpolate(across(row - 1), across(row), across(row + 1), across(row + 2), z - row);
}

struct Grade {
    double distance = std::numeric_limits<double>::infinity();
    double height = 0;
};

Grade grade_at(std::span<const Site> route, double west, double north, double limit) {
    Grade best;
    best.distance = limit;
    for (std::size_t i = 1; i < route.size(); ++i) {
        const auto a = route[i - 1], b = route[i];
        if (north < std::min(a.north, b.north) - limit || north > std::max(a.north, b.north) + limit ||
            west < std::min(a.west, b.west) - limit || west > std::max(a.west, b.west) + limit)
            continue;
        const double x = b.west - a.west, z = b.north - a.north;
        const double t = std::clamp(((west - a.west) * x + (north - a.north) * z) / (x * x + z * z), 0., 1.);
        const double distance = std::hypot(west - (a.west + x * t), north - (a.north + z * t));
        if (distance < best.distance)
            best = {distance, std::lerp(a.height, b.height, t)};
    }
    return best;
}

double shape_trail(double height, std::span<const Site> path, double west, double north, double shoulder,
                   double core) {
    const auto grade = grade_at(path, west, north, shoulder);
    return std::lerp(height, grade.height, 1 - smooth(core, shoulder, grade.distance));
}

Grade yard_exit_grade(std::span<const Site> path, double west, double north) {
    // The two projections at the last inside bend are equally close but
    // disagree in height by 20-24 cm five to six metres off the centreline.
    // Blend their grade near that bisector, leaving the trail outline and
    // its shoulder unchanged. Include both projections through the blend.
    constexpr double shoulder=18., band=.45;
    const auto first=grade_at(path.first(path.size()-1),west,north,shoulder+band);
    const auto last=grade_at(path.last(2),west,north,shoulder+band);
    const auto distance=std::min(first.distance,last.distance);
    const double t=smooth(-band,band,first.distance-last.distance);
    return {distance,std::lerp(first.height,last.height,t)};
}

std::span<const Site> entrance_fork(int team) {
    return team == 0 ? std::span<const Site>(north_entrance_fork) : std::span<const Site>(south_entrance_fork);
}

Site speed_room_center(int team) {
    const auto &centers = landscape_cached("gulch/landform/centers/8556", [] {
        const h3::Space space(curvature_radius);
        std::array<Site, team_count> result{};
        for (int i = 0; i < team_count; ++i) {
            const auto [west, north, height] = space.fermi(speed_room_pickup(i, space));
            result[i] = {west, north, height};
        }
        return result;
    });
    return centers[team];
}

// The survey, roads and both sides' approaches are immutable within a
// catalog. Several are identically sized Site tables. Looking them up in
// sequence displaced each other from the single-table memo on every ray
// sample. Retain the selected views in their own catalog, in authored order.
using Zones=HeightCoverage;
struct HeightSources {
    std::span<const std::array<double,relief_width>> survey = relief.values();
    std::array<std::span<const Site>,3> trails{midfield.values(),west_track.values(),east_track.values()};
    std::span<const Base> sides = bases.values();
    std::span<const Shoulder> ridges = shoulders.values();
    std::span<const SupplySite> pickups = supplies.values();
    std::span<const Site> camps = camp_pads.values();
    std::span<const Site> entries = speed_room_entries.values();
    std::span<const Site> crossings = ramp_crossings.values();
    std::span<const Site> thresholds = tunnel_thresholds.values();
    std::span<const std::size_t> mouths = tunnel_mouth_legs.values();
    std::span<const double> pitch = tunnel_floor_pitch.values();
    std::span<const Site> exit = graveyard_exit(0);
    Site marker = moon_roof_marker_site();
    std::array<std::span<const Site>,team_count> ramps, yards, terraces, tunnels, roofs;
    std::array<Site,team_count> chambers;
    HeightCoverage coverage;
    HeightSources() {
        auto &c=coverage;
        c.path(Zones::Middle,trails[0],14.);
        c.path(Zones::West,trails[1],14.);
        c.path(Zones::East,trails[2],14.);
        c.path(Zones::Gate,exit,18.);
        c.around(Zones::Wood,{-55.7813,271.0176,0.},11.5);
        c.around(Zones::Wood,mill_yard,17.);
        c.around(Zones::Wood,marker,5.1);
        for(const auto &p:camps)c.around(Zones::Wood,p,5.4);
        for(const auto &p:pickups)c.around(Zones::Wood,p.point,14.);
        for(const auto &r:ridges)
            c.around(Zones::Ridge,r.center,std::max(std::abs(r.width),std::abs(r.length)));
        for (int t = 0; t < team_count; ++t) {
            ramps[t] = approach(t,Lane::Ramp);
            yards[t] = approach(t,Lane::Graveyard);
            terraces[t] = forecourt_rise(t);
            tunnels[t] = approach(t,Lane::Tunnel);
            roofs[t] = roof_approach(t);
            chambers[t] = speed_room_center(t);
            const auto n=sides[t].hall.north;
            c.box(Zones::Hall,-38.,n-38.,38.,n+38.);
            c.around(Zones::Yard,sides[t].yard,11.);
            c.path(Zones::Yard,yards[t],17.);
            c.path(Zones::Yard,terraces[t],8.2);
            c.path(Zones::Ramp,ramps[t],16.);
            c.around(Zones::Deck,ramps[t][ramp_crossing_leg],6.3);
            c.around(Zones::Deck,ramps[t][ramp_crossing_leg+1],6.3);
            c.path(Zones::Mouth,tunnels[t],38.);
            c.path(Zones::Mouth,std::array{thresholds[t],tunnels[t].front()},5.3);
            // The bank centre extrapolates along the mouth axis. Its crest
            // can affect a point outside the apron polyline's own bounds.
            const auto mouth=tunnels[t][mouths[t]].north;
            c.box(Zones::Mouth,-Zones::edge,mouth-27.,Zones::edge,mouth+27.);
            c.path(Zones::Roof,roofs[t],8.);
            c.path(Zones::Bore,tunnels[t],24.);
            c.path(Zones::Bore,std::array{entries[t],chambers[t]},12.);
            c.around(Zones::Crossing,crossings[t],23.);
            const auto entry=entries[t];
            const double end=2*chambers[t].north-entry.north;
            c.box(Zones::Lodge,entry.west-13.,std::min(entry.north,end)-9.,
                               entry.west+13.,std::max(entry.north,end)+9.);
        }
    }
};

double ground_profile(double west, double north, const HeightSources &source, Zones::Mask regions) {
    double h = survey_relief(west, north, source.survey);
    h += .68 * std::sin(west * .197 + north * .083) * std::sin(north * .159 - west * .052);
    h += .35 * std::sin(west * .34 - north * .26);
    // The separate surveyed gazebo stands on the high eastern woodland shelf.
    // Its open floor is a local footing, never a second base or graveyard.
    if (regions & Zones::Wood)
        h = std::lerp(h, 66.17, 1 - smooth(6.2, 11.5, std::hypot(west + 55.7813, north - 271.0176)));
    for (unsigned i=0; i<source.trails.size(); ++i)
        if (regions & (Zones::Middle << i))
            h = shape_trail(h, source.trails[i], west, north, 14., 3.8);
    if (!(regions & ~(Zones::Middle | Zones::West | Zones::East)))return std::max(.9,h);
    for (int team = 0; team < team_count; ++team) {
        const auto &base = source.sides[team];
        if (std::abs(north - base.hall.north) > 245)
            continue;
        if (team == 1 && (regions & Zones::Wood))
            h = std::lerp(h, mill_yard.height,
                          1 - smooth(10., 17., std::hypot(west - mill_yard.west, north - mill_yard.north)));
        const double side = team == 0 ? 1. : -1.;
        const double across = -side * west, along = side * (base.hall.north - north);
        if (regions & Zones::Hall) {
            const double footprint = std::hypot(std::max({0., -24.4 - across, across - 15.1}),
                                                std::max({0., -14.2 - along, along - 19.2}));
            // A flat foundation keeps the courtyard, lower rooms and roof
            // supports clear of the hillside. The covered tunnel drops away.
            h = std::lerp(h, base.hall.height - .12, 1 - smooth(0., 11.5, footprint));
            const auto lobby_bank = std::hypot((across + 23.65) / 4.4, (along - 19.5) / 10.);
            const auto bank_margin = smooth(4., 6.0, std::abs(across + 18.7)) * smooth(10., 18.7, along);
            h += 2.9 * bank_margin * (1. - smooth(.19, 1., lobby_bank));
        }
        if (regions & Zones::Ridge) for (const auto &shoulder : source.ridges) {
            const auto p = shoulder.center;
            if (north * p.north < 0.)
                continue;
            const auto d = std::hypot((west - p.west) / shoulder.width, (north - p.north) / shoulder.length);
            h += std::max(0., p.height - h) * shoulder.blend * (1 - smooth(.16, 1., d));
        }
        const auto ramp = source.ramps[team];
        if (regions & Zones::Ramp) {
            h = shape_trail(h, ramp.subspan(ramp_crossing_leg + 1, ramp_entry_leg + 1 - ramp_crossing_leg),
                            west, north, 16., 5.0);
            h = shape_trail(h, ramp.subspan(ramp_entry_leg + 1), west, north, 13., 5.0);
        }
        const auto yard_route = source.yards[team];
        const auto yard = base.yard;
        if (regions & Zones::Yard)
            h = std::lerp(h, yard.height, 1 - smooth(5., 11., std::hypot(west - yard.west, north - yard.north)));
        Grade exit;
        if (team == 0 && (regions & Zones::Gate)) {
            // Round the downhill shoulder at the graveyard shelf. Wave
            // traffic needs more than a single walkable line at this bend.
            exit = yard_exit_grade(source.exit, west, north);
            h = std::lerp(h, exit.height, 1 - smooth(10., 18., exit.distance));
        }
        if (regions & (Zones::Ramp | Zones::Yard)) {
            const auto upper_ramp = ramp.first(ramp_crossing_leg + 1);
            const auto ramp_grade = grade_at(upper_ramp, west, north, 7.9);
            const auto outer_lobby = smooth(17.4, 18.7, along);
            auto yard_grade = grade_at(yard_route, west, north, 17.);
            // The yard surface overlaps the wider exit. Retain the rounded
            // grade wherever its shared leg is also nearest on this pass.
            if (exit.distance <= yard_grade.distance)
                yard_grade.height = exit.height;
            const auto terrace = grade_at(source.terraces[team], west, north, 8.2);
            const double outside_wall = std::max(smooth(23.95, 26.0, -across), smooth(19.6, 21.65, along));
            h = std::lerp(h, yard_grade.height, 1 - smooth(4.8, 17., yard_grade.distance));
            const double terrace_blend = smooth(-1., 2.6, yard_grade.distance - terrace.distance);
            h = std::lerp(h, terrace.height,
                          outside_wall * terrace_blend * (1 - smooth(3.4, 8.2, terrace.distance)));
            h = std::lerp(h, ramp_grade.height, outer_lobby * (1 - smooth(2.7, 7.9, ramp_grade.distance)));
        }
        const auto tunnel = source.tunnels[team];
        if (regions & Zones::Mouth) {
            const std::array throat{source.thresholds[team], tunnel.front()};
            const auto mouth_leg = source.mouths[team];
            const auto mouth = tunnel[mouth_leg];
            const double mouth_distance = side * (north - mouth.north);
            h = shape_trail(h, throat, west, north, 5.3, 3.9);
            h = shape_trail(h, tunnel, west, north, 8.4, 4.6);
            // Open the valley floor in front of the mouth. Let the bank rise
            // immediately behind the facade and keep the ramp on its own grade.
            const auto apron = grade_at(tunnel.subspan(mouth_leg - 1), west, north, 38.);
            const auto ramp_side = grade_at(ramp.subspan(ramp_entry_leg - 2), west, north, 13.).distance;
            const double frontage = smooth(-38., -17., mouth_distance) * (1 - smooth(-.8, 7.5, mouth_distance));
            h = std::lerp(h, apron.height, frontage * (1 - smooth(12.5, 36., apron.distance)) *
                                               smooth(5.8, 12., ramp_side));
            const double sill = mouth.height - source.pitch[team] * mouth_distance;
            const double approach_blend = smooth(-16., -8., mouth_distance) * (1 - smooth(-1., 2., mouth_distance)) *
                                          (1 - smooth(5.2, 9.4, apron.distance));
            h = std::lerp(h, sill + .24, approach_blend);
            // This is the native upper surface. The excavation leaves a separate
            // walkable tunnel floor below the continuous shoulder.
            const auto inner = tunnel[mouth_leg - 1];
            const double bank_center =
                std::lerp(mouth.west, inner.west, mouth_distance / std::abs(inner.north - mouth.north));
            const double across_bank = std::abs(west - bank_center);
            const double bank = smooth(2.8, 7.4, mouth_distance) * (1 - smooth(18.3, 26.5, mouth_distance)) *
                                (1 - smooth(10.8, 27., across_bank));
            const double crest = mouth.height + 12.4 + .06 * mouth_distance + .17 * std::sin(west * .21);
            h = std::lerp(h, crest, bank);
        }
        if ((regions & Zones::Roof) && std::abs(north - tunnel_branch_station * side) < 36.) {
            // Keep the lower tunnel open beneath the upper landing.
            const double tunnel_side = grade_at(tunnel, west, north, 10.).distance;
            const auto upper = source.roofs[team];
            const double branch_distance = std::abs(north - upper.front().north);
            const double roof_seam = smooth(14.6, 14.95, across) *
                                     (1. - smooth(1.7, 3.2, std::abs(along - 16.85)));
            const double outside = std::max({roof_seam, smooth(16.9, 17.45, along),
                                              smooth(15.35, 18.3, across)});
            const double strength =
                outside * std::max(smooth(4.1, 6.7, tunnel_side), 1 - smooth(1.4, 3.1, branch_distance));
            h = std::lerp(h, shape_trail(h, upper, west, north, 8., 2.8), strength);
        }
        // Give the two high-road landings a continuous grade at the deck ends.
        if (regions & Zones::Deck) for (const auto leg : {ramp_crossing_leg, ramp_crossing_leg + 1}) {
            const auto landing = ramp[leg];
            h = std::lerp(h, landing.height - .09,
                          1 - smooth(3., 6.3, std::hypot(west - landing.west, north - landing.north)));
        }
        // Cut the chamber under the crossing, including the terrain cells
        // outside its wall meshes, while retaining support at both deck ends.
        if (!(regions & Zones::Lodge)) continue;
        const auto speed = source.chambers[team];
        const auto entry = source.entries[team];
        const double depth = side * (west - entry.west);
        const double center = std::lerp(entry.north, speed.north,
                                        std::clamp(depth / std::abs(speed.west - entry.west), 0., 2.));
        const double recess = smooth(.2, 2.1, depth) * (1 - smooth(9.45, 12.3, depth)) *
                              (1 - smooth(5.65, 8.25, std::abs(north - center)));
        h = std::lerp(h, entry.height - .08, recess);
    }
    if (!(regions & Zones::Wood))return std::max(.9,h);
    for (const auto &supply : source.pickups)
        if (supply.type != Supply::Speed && std::abs(north - supply.point.north) < 14) {
            const auto p = supply.point;
            h = std::lerp(h, p.height, 1 - smooth(4.4, 13., std::hypot(west - p.west, north - p.north)));
        }
    // Native adaptations at the five accepted surveyed camps. Keep each
    // source-fitted origin at its existing centre height, while smoothing the
    // small entry/interior footprint independently of the surrounding bank.
    // The omitted tent beside the main ramp receives no terrain alteration.
    for (const auto &pad : source.camps) {
        const double distance = std::hypot(west - pad.west, north - pad.north);
        if (distance < 5.4)
            h = std::lerp(h, pad.height, 1 - smooth(3.2, 5.4, distance));
    }
    // A small native earth shelf supports the Moonwood roof-path marker. The
    // original single centre sample left its posts and roof inside the bank.
    // The marker is an estimated native detail, not a surveyed source object;
    // the shelf fades out before the centre of the existing roof route.
    if (north > 0.) {
        const auto marker = source.marker;
        const double distance = std::hypot(west - marker.west, north - marker.north);
        if (distance < 5.1)
            h = std::lerp(h, marker.height, 1 - smooth(2.8, 5.1, distance));
    }
    return std::max(.9, h);
}

double height_profile(double west, double north, bool indexed) {
    const auto &source = landscape_cached("gulch/landform/height-sources", [] { return HeightSources{}; });
    const auto regions = indexed ? source.coverage.at(west,north) : ~Zones::Mask{};
    double h = ground_profile(west, north, source, regions);
    if (!(regions & (Zones::Bore|Zones::Crossing)))return h;
    const int team = north < 0 ? 1 : 0;
    const double side = team == 0 ? 1. : -1.;
    const auto tunnel = source.tunnels[team];
    const auto mouth = tunnel[source.mouths[team]];
    const double depth = side * (north - mouth.north);
    if (depth <= 2.5 || std::abs(north) >= 254.)
        return h;
    // The lower route is a native support inside excavated air. The height
    // recipe describes the separate, continuous earth surface above it.
    const auto bore = grade_at(tunnel.first(source.mouths[team] + 1), west, north, 24.);
    const double length_blend = smooth(2.5, 8., depth) * (1 - smooth(247., 254., std::abs(north)));
    double weight = length_blend * (1 - smooth(5.7, 23., bore.distance));
    const auto roof_exit = grade_at(source.roofs[team].subspan(1), west, north, 8.);
    // Only the side exit opens to the sky. Keep its outside path at its
    // original grade while retaining the earth over the central bore.
    weight *= smooth(2.6, 6.7, roof_exit.distance);
    h = std::max(h, std::lerp(h, bore.height + 12.2, weight));
    const auto entry = source.entries[team];
    const std::array chamber_axis{entry, source.chambers[team]};
    const auto chamber = grade_at(chamber_axis, west, north, 12.);
    const double chamber_weight = length_blend * (1 - smooth(4.5, 11.5, chamber.distance));
    h = std::max(h, std::lerp(h, entry.height + 12.1, chamber_weight));
    // Blend the two shoulders into the edges of the exposed landing. At
    // the junction the main bore still needs its full overhead cover.
    const auto landing = source.roofs[team][1];
    const double outward = (landing.west - west) * side;
    const double lateral = std::abs(north - landing.north);
    if (outward > -2.2 && outward < 3. && lateral < 6.) {
        const double apron = smooth(-2.2, -.65, outward) * (1 - smooth(.85, 3., outward)) *
                             (1 - smooth(3.8, 6., lateral));
        h = std::min(h, std::lerp(h, landing.height, apron));
    }
    const auto crossing = source.crossings[team];
    if (std::abs(west - crossing.west) < 23. && std::abs(north - crossing.north) < 17.) {
        // Settle the earth below the existing upper paving in its actual
        // native plane. A constant chart-height cap lets a triangular bank
        // protrude through the curved world's flat local deck.
        static const h3::Space space(curvature_radius);
        const auto &frames = landscape_cached("gulch/landform/frames/19626", [&] {
            std::array<h3::Frame, team_count> result;
            for (int side = 0; side < team_count; ++side) {
                const auto ramp = approach(side, Lane::Ramp);
                const auto from = space.ground(ramp[ramp_crossing_leg].native(space));
                const auto toward = space.ground(ramp[ramp_crossing_leg + 1].native(space));
                const auto axes = space.frame(from);
                const auto ray = space.log(from, toward);
                const double yaw = std::atan2(space.dot(ray, axes.east), space.dot(ray, axes.north));
                result[side] = space.frame(ramp_crossings[side].native(space), yaw);
            }
            return result;
        });
        const auto base = space.from_fermi(west, north);
        const auto frame = frames[team];
        // The deck passes through its origin: dot(up, lift(base, height))=0.
        const double plane_height = curvature_radius * std::atanh(-space.dot(frame.up, base) / frame.up.y);
        const auto on_plane = space.lift(base, plane_height);
        const auto local = space.log(crossing.native(space), on_plane);
        const double across = std::abs(space.dot(local, frame.east));
        const double along = std::abs(space.dot(local, frame.north));
        const double cap = (1 - smooth(4.8, 6.0, across)) * (1 - smooth(12.9, 15., along));
        h = std::min(h, std::lerp(h, plane_height - .18, cap));
    }
    return h;
}

double height_at(double west,double north) { return height_profile(west,north,true); }

std::array<double, 2> cover_at(double west, double north, double trail) {
    const int team = north < 0 ? 1 : 0;
    const auto &base = bases[team];
    const double hall = std::hypot(west, north - base.hall.north);
    double paved = std::max(.35 * trail, 1 - smooth(12., 27., hall));
    const auto fork = grade_at(entrance_fork(team), west, north, 5.9).distance;
    paved = std::max(paved, .86 * (1 - smooth(1.75, 5.9, fork)));
    if (std::abs(north) > 123.) {
        const double upper = grade_at(roof_approach(team), west, north, 6.).distance;
        const auto ramp = grade_at(approach(team, Lane::Ramp), west, north, 6.).distance;
        const auto yard = grade_at(approach(team, Lane::Graveyard), west, north, 6.).distance;
        const auto terrace = grade_at(forecourt_rise(team), west, north, 6.).distance;
        paved = std::max({paved, .93 * (1 - smooth(2., 4.7, upper)),
                          .93 * (1 - smooth(2.2, 5.8, ramp)), .68 * (1 - smooth(1.8, 5.5, yard)),
                          .78 * (1 - smooth(1.8, 4.0, terrace))});
    }
    const double dry = 1 - smooth(-18., 32., north + 7 * std::sin(west * .038) + 3 * std::sin(west * .12));
    return {paved, dry};
}

double grass_at(double west, double north, double height) {
    if (north < -15 || height > 48)
        return 0.;
    const auto &hall = bases[0].hall;
    const double clearing = smooth(12., 26., std::hypot(west, north - hall.north));
    const double paved = 1 - smooth(.40, .84, cover_at(west, north, 0.)[0]);
    double camp_grass = 1.;
    for (const auto &pad : camp_pads)
        camp_grass *= smooth(3.1, 4.2, std::hypot(west - pad.west, north - pad.north));
    return clearing * paved * camp_grass * (.52 + .28 * std::sin(west * .17 + north * .086)) *
           (1 - .93 * trail_at(west, north));
}

double center_at(double) {
    return 0.;
}

std::vector<double> stations(double edge, double spacing) {
    std::vector<double> result;
    for (double at = -edge; at <= edge; at += spacing)
        result.push_back(at);
    return result;
}

} // namespace

double reference_height(double west,double north) { return height_profile(west,north,false); }

std::span<const Site> approach(int team, Lane lane) {
    switch (lane) {
    case Lane::Tunnel:
        return team == 0 ? std::span<const Site>(north_tunnel) : std::span<const Site>(south_tunnel);
    case Lane::Ramp:
        return team == 0 ? std::span<const Site>(north_ramp) : std::span<const Site>(south_ramp);
    case Lane::Graveyard:
        return team == 0 ? std::span<const Site>(north_yard) : std::span<const Site>(south_yard);
    }
    throw std::invalid_argument("Unknown Gulch approach");
}

ExcavationPlacement tunnel_cut(int team) {
    const auto path = approach(team, Lane::Tunnel);
    const auto leg = tunnel_mouth_legs[team];
    const auto mouth = path[leg];
    const h3::Space space(curvature_radius);
    const auto base = space.ground(mouth.native(space));
    const auto axes = space.frame(base);
    const auto inward = space.log(base, space.ground(path[leg - 1].native(space)));
    const auto yaw = std::atan2(-space.dot(inward, axes.east), -space.dot(inward, axes.north));
    return {{mouth.west, mouth.north, mouth.height},
            yaw,
            {.bounds = {-6.9, 6.9, -38., 8.2}, .opening = {-5.5, 5.5, -7.9, 4.35},
             .bottom = -1.5, .ceiling = 9.7}};
}

std::vector<Site> tunnel_floor_route(int team) {
    const auto path = approach(team, Lane::Tunnel);
    std::vector<Site> result{tunnel_thresholds[team]};
    result.insert(result.end(), path.begin(), path.begin() + tunnel_mouth_legs[team] + 1);
    return result;
}

std::vector<ExcavationPlacement> covered_tunnel_cuts() {
    const h3::Space space(curvature_radius);
    // Keep the existing clipped mouths first, so their lining and aperture
    // continue to share the exact entrance footprint.
    std::vector<ExcavationPlacement> result{tunnel_cut(0), tunnel_cut(1)};
    const auto heading = [&](h3::Vec from, h3::Vec to) {
        const auto base = space.ground(from);
        const auto frame = space.frame(base);
        const auto ray = space.log(base, space.ground(to));
        return std::atan2(space.dot(ray, frame.east), space.dot(ray, frame.north));
    };
    for (int team = 0; team < team_count; ++team) {
        const auto route = tunnel_floor_route(team);
        for (std::size_t leg = 1; leg < route.size(); ++leg) {
            const auto a = route[leg - 1].native(space), b = route[leg].native(space);
            const int panels = std::max(1, static_cast<int>(std::ceil(space.dist(a, b) / 14.)));
            for (int panel = 0; panel < panels; ++panel) {
                const auto start = space.interpolate(a, b, double(panel) / panels);
                const auto end = space.interpolate(a, b, double(panel + 1) / panels);
                const auto center = space.interpolate(start, end, .5);
                const auto site = space.fermi(center);
                const double half = space.dist(space.ground(start), space.ground(end)) * .5 + 1.8;
                result.push_back({site, heading(center, end),
                    {.bounds = {-4.9, 4.9, -half, half}, .opening = {-4.9, 4.9, -half, half},
                     .bottom = -5., .ceiling = 8., .open_to_surface = false}});
            }
        }
        const auto entry = speed_room_entries[team];
        result.push_back({{entry.west, entry.north, entry.height}, speed_room_yaw(team, space),
            {.bounds = {-9.3, 4.9, -9.4, 9.4}, .opening = {-9.3, 4.9, -9.4, 9.4},
             .bottom = -4., .ceiling = 7.3, .open_to_surface = false}});
        const auto branch = roof_approach(team);
        const auto outside = branch[1];
        // Cut only under the 6.7 m landing. A wider cavity left a slot
        // beside each side of the paving where a jumper could fall 4 m
        // below the tunnel and never reach walkable support again.
        constexpr double half_landing_cut = 3.25;
        result.push_back({{outside.west, outside.north, outside.height},
            heading(branch[0].native(space), outside.native(space)),
            {.bounds = {-half_landing_cut, half_landing_cut, -10., 2.},
             .opening = {-half_landing_cut, half_landing_cut, -2.1, 1.2},
             .bottom = -4., .ceiling = 5.9}});
    }
    return result;
}

double speed_room_yaw(int team, const h3::Space &space) {
    const auto center = space.ground(speed_room_entries[team].native(space));
    const auto axes = space.frame(center);
    const auto toward_midfield = space.ground(approach(team, Lane::Tunnel)[3].native(space));
    const auto forward = space.log(center, toward_midfield);
    return std::atan2(space.dot(forward, axes.east), space.dot(forward, axes.north));
}

h3::Vec speed_room_pickup(int team, const h3::Space &space) {
    const auto entry = speed_room_entries[team].native(space);
    // Midway between the sill and the back wall, on the chamber floor.
    return space.offset(entry, -5.57, -.025, 0., speed_room_yaw(team, space));
}

std::span<const Site> roof_approach(int team) {
    return team == 0 ? std::span<const Site>(north_roof) : std::span<const Site>(south_roof);
}

Site moon_roof_marker_site() {
    const auto route = roof_approach(0);
    const auto bend = route[route.size() - 4];
    return {bend.west - 5.4, bend.north, bend.height + .15};
}

std::span<const Site> forecourt_rise(int team) {
    return team == 0 ? std::span<const Site>(north_forecourt) : std::span<const Site>(south_forecourt);
}

std::span<const Site> graveyard_exit(int team) {
    return team == 0 ? std::span<const Site>(north_yard).subspan(6, 4)
                     : std::span<const Site>(south_yard).subspan(4, 4);
}

std::span<const Site> graveyard_return(int team) {
    const auto path = approach(team, Lane::Graveyard);
    const auto exit = graveyard_exit(team);
    // The return branch ends at the yard, independently of how many field
    // checkpoints follow it. Counting the remaining route sent guards toward
    // two downfield points before they could turn home.
    return path.first(static_cast<std::size_t>(exit.data() - path.data()) + 1);
}

double trail_at(double west, double north) {
    double distance = 8.;
    const auto check = [&](std::span<const Site> path) {
        distance = std::min(distance, grade_at(path, west, north, distance).distance);
    };
    check(midfield);
    check(east_track);
    check(west_track);
    const int team = north < 0 ? 1 : 0;
    check(approach(team, Lane::Tunnel).subspan(tunnel_mouth_legs[team]));
    for (const auto lane : {Lane::Ramp, Lane::Graveyard})
        check(approach(team, lane));
    check(roof_approach(team).subspan(1));
    check(forecourt_rise(team));
    check(entrance_fork(team));
    return 1 - smooth(2.2, 6.7, distance);
}

MapRecipe field_recipe() {
    MapRecipe recipe;
    recipe.id = "gulch:timberline";
    recipe.name = title;
    recipe.radius = 456;
    recipe.curvature_radius = curvature_radius;
    recipe.grass = {.23f, .34f, .16f};
    recipe.road_color = {.35f, .36f, .30f};
    recipe.fog_density = .00155;
    recipe.fog_color = {.53f, .65f, .67f};
    recipe.ambient_light = .94;
    recipe.underground_light = .39;
    recipe.daylight_sky = true;
    recipe.water = {.19f, .29f, .235f};
    recipe.layout = TerrainLayout{
        .homes = {{bases[0].hall.west, bases[0].hall.north}, {bases[1].hall.west, bases[1].hall.north}},
        .height = height_at,
        .trail = trail_at,
        .strip = FermiStrip{center_at, stations(half_width, 3.), stations(half_length, 3.)},
        .shallow_depth = [](double, double) { return .75; },
        .water_region = [](double w, double n) {
            const auto cell = liquid_cell(w,n);
            if (!cell) return 0.;
            const double depth = cell->level - height_at(w,n);
            return depth > .015 && depth <= .65 ? 1. + std::round(cell->level * 100.) : 0.;
        },
        .water_elevation = [](double w, double n) {
            const auto cell = liquid_cell(w,n);
            return cell ? cell->level : 0.;
        },
        .excavations = covered_tunnel_cuts(),
        .ground_cover = cover_at,
        .grass_cover = grass_at,
        .dry_transition = true};
    recipe.layout->surface_detail = [](double w, double n) { return liquid_cell(w,n) ? 1.2 : 0.; };
    recipe.layout->parallel_terrain_sight = true;
    return retain_landscape(std::move(recipe));
}

} // namespace curved::gulch
