#include "modes/valley/landform.hpp"
#include "modes/valley/battlefield.hpp"
#include <algorithm>
#include <cmath>

namespace curved::valley {
namespace {
// Streets and building footprints keep their local metre scale. The three
// open stretches between districts supply the distance between settlements.
static const LandscapeTable<std::array<double, 2>,8> districts{"valley/controls-landform-cpp/districts"};
static const LandscapeTable<std::array<double, 2>,11> road{"valley/controls-landform-cpp/road"};

double ease(double x) {
    const double t = std::clamp(x, 0., 1.);
    return t * t * (3 - 2 * t);
}
double sq(double x) {
    return x * x;
}
double shelf_height(double north) {
    return frostbrook_floor + 1.55 * ease((north - 8) / 16) + 13 * ease((north - 50) / 206) +
           15 * ease((north - 326) / 185) + 24 * ease((north - 580) / 304);
}

PassageKnot road_junction(double north) {
    return {north, road_center(north), shelf_height(std::abs(north))};
}

double passage_across(PassageSection section, double east) {
    // Convert the east-axis difference to a local transverse distance. The
    // Fermi north scale grows away from the reference geodesic.
    const double shear = section.east_per_north / std::cosh(section.east / curvature_radius);
    return std::abs(east - section.east) / std::sqrt(1. + shear * shear);
}

double ford_center(double east) {
    return east < 0 ? frostbrook_fords.front() : frostbrook_fords.back();
}

double ford_gravel(double width, double north) {
    return -.15 + .046 * std::sin(width * 1.53 + north * .57) + .032 * std::cos(north * 1.32 - width * .42);
}

double graded_run(double progress) {
    // Round the toe and crest while keeping most of the run at one grade.
    constexpr double shoulder = .15;
    const double t = std::clamp(progress, 0., 1.);
    if (t < shoulder)
        return t * t / (2 * shoulder * (1 - shoulder));
    if (t > 1 - shoulder)
        return 1 - sq(1 - t) / (2 * shoulder * (1 - shoulder));
    return (t - shoulder / 2) / (1 - shoulder);
}

double frostbrook_bank(double east, double north, double dry_height) {
    const double width = std::abs(east);
    if (width >= 73. || std::abs(north) >= 25.)
        return dry_height;
    // Keep the bridge abutments on the raised shelf. Beyond their outer
    // rails, widen the banks into gravel fords and continue into the ravine
    // and Mirror Tarn. The inner bend carries the stream under the causeway.
    const double flank = ease((width - 18.55) / 7.2);
    const double headwater = ease((width - 39.) / 19.);
    const double channel_center = frostbrook_channel_north(east);
    const double bed_edge = 1.05 + flank * (.19 + .19 * std::cos(width * .46));
    const double inner_bank = 1 - ease((width - 5.7) / 5.);
    const double bank_edge = std::lerp(4.60 + flank * (9.15 + .66 * std::sin(width * .32)) + 1.8 * headwater,
                                       2.72, inner_bank);
    const double section = 1 - ease((std::abs(north - channel_center) - bed_edge) / (bank_edge - bed_edge));
    if (section == 0.)
        return dry_height;
    const double extent = 1 - ease((width - 62.) / 11.);
    const double ford = 1 - ease((std::abs(east - ford_center(east)) - 2.65) / 3.05);
    const double gravel = ford_gravel(width, north);
    return std::lerp(dry_height, std::lerp(-.59, gravel, ford), extent * section);
}

double frostbrook_wade_depth(double east, double north) {
    const double width = std::abs(east);
    return width > 21.8 && width < 34.5 && std::abs(north) < 14.8 ? .46 : 0.;
}

double grade(double east, double north) {
    const double local = east - road_center(north), length = std::abs(north), width = std::abs(local);
    const double shelf = shelf_height(length);
    double higher_ground = 0.;
    // The shoulder is at least 49 - 10 - 6 metres from the road.
    if (width > 33.) {
        const double side = std::copysign(1., local);
        const double shoulder = 49 + 10 * std::sin(length * .012) + 6 * std::sin(north * .021 + side);
        if (width > shoulder) {
            const double rise_width = 66 + 12 * std::sin(north * .008 + side * 1.9);
            const double ridge = ease((width - shoulder) / rise_width);
            const double crest = 61 + 15 * std::sin(north * .013 + local * .019) + 10 * std::cos(north * .023);
            // Fracture lines give the exposed shoulders smaller ribs and hollows.
            const double fracture = 3.8 * std::cos(north * .062 + local * .106) +
                                    1.6 * std::sin(north * .118 - local * .083);
            higher_ground = ridge * (crest + 8 * std::sin(local * .057 + north * .021) + fracture);
        }
    }
    const double drifts = width > 11. ? .8 * ease((width - 11) / 24) * std::sin(local * .16) * std::cos(north * .076) : 0.;
    const double boundary = 29 * ease((width - 212) / 35) + 26 * ease((length - 1022) / 36);
    double natural = frostbrook_bank(local, north, shelf + higher_ground + drifts + boundary);
    const auto foundation = [&](double x, double z, double radius, double verge = 3.) {
        const double offset = sq(east - x) + sq(north - z);
        if (offset < sq(radius + verge))
            natural = std::lerp(natural, shelf_height(std::abs(z)),
                                1 - ease((std::sqrt(offset) - radius) / verge));
    };
    foundation(-24., -14., 7.1);
    foundation(25., 26.5, 6.7);
    const double mine_x = std::abs(width - 39.3);
    const double mine_z = std::abs(north - std::copysign(13.5, local));
    const double pad = (1 - ease((mine_x - 7.8) / 4.4)) * (1 - ease((mine_z - 4.65) / 3.45));
    natural = std::lerp(natural, shelf_height(13.5), pad);
    if (north < 0 && length < 10.4 && std::abs(local - frostbrook_fords.front()) < 4.5) {
        // The western ford meets the mine apron. Blend them along the
        // approach rather than superimposing a second steep bank edge.
        const double lane = 1 - ease((std::abs(local - frostbrook_fords.front()) - 1.85) / 2.65);
        const double join = 1 - ease((length - 8.85) / 1.55);
        const double shore = ease((length - 1.0) / 1.4);
        const double ramp = std::lerp(ford_gravel(width, north), shelf_height(13.5),
                                      graded_run((length - 1.05) / 7.80));
        natural = std::lerp(natural, ramp, lane * join * shore);
    }

    // The junctions share the road's height. Keep the road and immediate
    // flag approaches intact while the cuts open into the hills.
    if (width < 7.)
        return natural;
    const double clear_road = ease((width - 7.) / 14.);
    for (const auto &passage : passages()) {
        const double into = north - passage.knots.front().north, out = passage.knots.back().north - north;
        if (into <= 0. || out <= 0.)
            continue;
        const auto section = passage_section(passage, north);
        const double terrace = 1 - ease((std::abs(north - passage.station) - .55 * passage.terrace_depth) /
                                        (.45 * passage.terrace_depth));
        const double flat_width = std::lerp(passage.half_width + 2., passage.terrace_width, terrace);
        const double cut = 1 - ease((passage_across(section, east) - flat_width) / 22.);
        natural = std::lerp(natural, section.height, cut * clear_road * ease(into / 18.) * ease(out / 18.));
    }
    // Two separately graded access cuts carry the mine galleries and their
    // approaches. The southern cut joins the existing camp passage at its
    // authored height; the northern cut crosses the ridge behind Northwatch.
    for (const auto &mine : mine_terraces) {
        const double road_east = road_center(mine.north);
        if (east < road_east || east > mine.east + 27. || std::abs(north - mine.north) > 16.)
            continue;
        const double across = 1 - ease((std::abs(north - mine.north) - 9.) / 7.);
        const double along = 1 - ease((east - mine.east - 22.) / 5.);
        const double progress = ease((east - road_east) / std::max(1., mine.east - road_east - 16.));
        const double target = std::lerp(shelf_height(std::abs(mine.north)), mine.height, progress);
        natural = std::lerp(natural, target, across * along * clear_road);
    }
    if (east > 49. && east < 94. && std::abs(north - mirror_tarn[1]) < 39.) {
        const double x = (east - mirror_tarn[0]) / 17., z = (north - mirror_tarn[1]) / 23.;
        const double basin = std::hypot(x + .09 * std::sin(z * 4.7) + .12 * z,
                                        z + .08 * std::sin(x * 4.3) - .13 * x * x);
        const double bank_height = std::lerp(-.70, 7.5, ease((basin - .61) / .43));
        const double rim = (1 - ease((basin - 1.12) / .48)) * ease((east - 49.) / 6.);
        natural = std::lerp(natural, bank_height, rim);
        // Open an inlet through the Tarn's western rim where Frostbrook joins it.
        if (east < 62.) {
            const double off = std::abs(north - frostbrook_channel_north(east));
            const double inlet = (1 - ease((off - 1.25) / 4.25)) *
                                 ease((east - 48.) / 2.) * (1 - ease((east - 56.) / 6.));
            natural = std::lerp(natural, std::min(natural, -.59), inlet);
        }
    }
    // Each outwork and graveyard has a dry shelf that blends into the slope.
    const double side = std::copysign(1., north);
    if (std::abs(length - frostbrook_tower_north) < 16.1) {
        const double tower_north = side * frostbrook_tower_north;
        foundation(road_center(tower_north) - side * frostbrook_tower_offset, tower_north, 9.1, 7.);
    }
    if (std::abs(length - forward_graveyard_north) < 17.1) {
        const double yard_north = side * forward_graveyard_north;
        foundation(road_center(yard_north) + side * forward_graveyard_offset, yard_north, 9.1, 8.);
    }
    if (std::abs(north - 850.) < 24.)
        foundation(road_center(850.) + 41., 850., 14., 9.);
    const double emberwatch_north = -station_north(37.);
    if (std::abs(north - emberwatch_north) < 23.)
        foundation(road_center(emberwatch_north) - 22., emberwatch_north, 14., 8.);
    if (std::abs(north + 962.) < 23.)
        foundation(road_center(-962.) + 27., -962., 14., 8.);
    if (std::abs(north + 941.) < 23.)
        foundation(road_center(-941.) - 27., -941., 14., 8.);
    if (length > starting_cave_north - 31. && length < starting_cave_north + 31. && local * north > 0.) {
        const double across = length - starting_cave_north;
        const double face = starting_cave_offset - 4.35 + .36 * std::sin(across * .24);
        const double shoulder = 1 - ease((std::abs(across) - 15.) / 16.);
        const double extent = 1 - ease((width - starting_cave_offset - 29.) / 15.);
        const double ridge = shelf + 18.6 * ease((width - face) / 8.1);
        natural = std::lerp(natural, ridge, shoulder * extent);
    }
    return natural;
}

double trail(double east, double north) {
    const double local = east - road_center(north), length = std::abs(north), width = std::abs(local);
    const double main = std::abs(local - 1.4 * std::sin(north * .023));
    const bool east_bank = std::signbit(local) == std::signbit(north);
    const auto shelf_offset = shelf_trail_offset(north, east_bank);
    const double shelf = shelf_offset ? .86 * (1 - ease((std::abs(local - *shelf_offset) - 1.5) / 2.7)) : 0.;
    double approach = .86 * (1 - ease((length - 20) / 4)) *
                      (1 - ease((std::abs(width - frostbrook_bridge_east) - 1.5) / 2.7));
    if (length > 15. && length < forward_graveyard_north + 6. && width < forward_graveyard_offset + 13.) {
        for (const auto &lane : frostbrook_approaches()) {
            for (std::size_t i = 1; i < lane.size(); ++i) {
                const auto [ax, az] = lane[i - 1];
                const auto [bx, bz] = lane[i];
                const double dx = bx - ax, dz = bz - az;
                const double t = std::clamp(((east - ax) * dx + (north - az) * dz) / (dx * dx + dz * dz), 0., 1.);
                // This distance only blends the painted trail into the snow.
                const double distance = std::hypot(east - std::lerp(ax, bx, t), north - std::lerp(az, bz, t));
                approach = std::max(approach, .86 * (1 - ease((distance - 1.8) / 2.1)));
            }
        }
    }
    const double cemetery = .90 * (1 - ease((std::hypot(east, north - 1.5) - 8.) / 3.));
    const double ford = length < 18. ? .69 * (1 - ease((length - 13.5) / 4.5)) *
                        (1 - ease((std::abs(local - frostbrook_ford_east(ford_center(local), north)) - 1.15) / 2.55)) : 0.;
    double branch = 0.;
    if (width < 39.) {
        const auto &crossings = landscape_cached("valley/landform/crossings/11306", [&] { return std::array{station_north(14.), station_north(37.), station_north(45.),
                                          station_north(70.), station_north(87.)}; });
        const double bend = .075 * width + 1.4 * std::sin(std::copysign(1., north) * local * .118);
        double cross = 0.;
        for (const double crossing : crossings)
            cross = std::max(cross, 1 - ease((std::abs(length - crossing + bend) - 1.5) / 1.8));
        branch = cross * (1 - ease((width - 25) / 14));
    }
    double mine = 0.;
    for (const auto &site : mine_terraces) {
        const double road_east = road_center(site.north);
        if (east >= road_east && east <= site.east + 10.)
            mine = std::max(mine, .86 * (1 - ease((std::abs(north - site.north) - 3.) / 2.)));
    }
    double back_trail = 0.;
    for (const auto &passage : passages()) {
        if (north < passage.knots.front().north || north > passage.knots.back().north)
            continue;
        const double across = passage_across(passage_section(passage, north), east);
        back_trail = std::max(back_trail, .82 * (1 - ease((across - passage.half_width) / 1.65)));
    }
    const double cave_track = local * north > 0. && width < starting_cave_offset - 1.
        ? (1 - ease((std::abs(length - starting_cave_north) - std::lerp(3.6, 10., ease((width - 16.) / 15.))) / 3.6)) *
              (1 - ease((width - starting_cave_offset + 4.) / 3.)) : 0.;
    return std::max({1 - ease((main - 3.2) / 2.6), cemetery, shelf, approach, ford, branch, mine, back_trail,
                     cave_track});
}

template<class Step>
std::vector<double> symmetric_knots(double limit, Step step) {
    std::vector<double> positive;
    for (double p = 0; p < limit; p += step(p))
        positive.push_back(p);
    positive.push_back(limit);
    std::vector<double> knots;
    knots.reserve(2 * positive.size() - 1);
    for (auto p = positive.rbegin(); p != positive.rend() && *p > 0; ++p)
        knots.push_back(-*p);
    knots.insert(knots.end(), positive.begin(), positive.end());
    return knots;
}
} // namespace

double station_north(double station) {
    const double north = std::abs(station);
    const auto next = std::upper_bound(districts.begin(), districts.end(), north,
                                      [](double n, const auto &d) { return n < d[0]; });
    if (next == districts.end())
        return std::copysign(north + districts.back()[1] - districts.back()[0], station);
    const auto &a = *(next - 1), &b = *next;
    return std::copysign(std::lerp(a[1], b[1], (north - a[0]) / (b[0] - a[0])), station);
}

double road_center(double north) {
    const double length = std::abs(north);
    const auto next = std::upper_bound(road.begin(), road.end(), length,
                                      [](double n, const auto &p) { return n < p[0]; });
    if (next == road.end())
        return road.back()[1];
    const auto &a = *(next - 1), &b = *next;
    return (north < 0 ? -1. : 1.) * std::lerp(a[1], b[1], ease((length - a[0]) / (b[0] - a[0])));
}

ExcavationPlacement starting_cave(int team) {
    const double side = team == 0 ? 1. : -1.;
    const double north = side * starting_cave_north;
    const double east = road_center(north) + side * (starting_cave_offset + 14.);
    const double height = shelf_height(starting_cave_north) + .035;
    const h3::Space space(curvature_radius);
    const auto floor = space.from_fermi(east, north, height);
    const auto ray = space.log(floor, space.from_fermi(road_center(north), north, height));
    const auto axes = space.frame(floor);
    const double yaw = std::atan2(space.dot(ray, axes.east), space.dot(ray, axes.north));
    return {{east, north, height}, yaw,
            {.bounds = {-10.4, 10.4, -13.5, 36.}, .opening = {-10.4, 10.4, 14.65, 33.65},
             .bottom = -.58, .ceiling = 4.80}};
}

double frostbrook_channel_north(double east) {
    const double width = std::abs(east);
    const double bend = 1 - ease((width - 5.7) / 8.);
    const double headwater = ease((width - 39.) / 19.);
    const double flank = ease((width - 18.55) / 7.2);
    return frostbrook_culvert_north * bend + headwater * (east > 0 ? mirror_tarn[1] : 8.4) +
           flank * .24 * std::sin(width * .39);
}

double frostbrook_ford_east(double ford, double north) {
    if (ford < 0) {
        // The south approach goes between the chapel and the mine's porch.
        const double turn = ease((north + 14.7) / 3.4) * (1 - ease((north + 4.4) / 3.2));
        return ford + 1.80 * turn;
    }
    // Follow the gravel bank before turning into the east ford.
    return ford + 6.5 * (1 - ease((north + 10.7) / 6.6));
}

const std::array<FrostbrookTrail, 4> &frostbrook_approaches() {
    const auto tower = [](double side) -> FrostbrookTrail {
        return {{{-side * frostbrook_bridge_east, side * 20.},
                 {road_center(side * frostbrook_tower_north) - side * frostbrook_tower_flag_offset,
                  side * frostbrook_tower_north},
                 {road_center(side * 59.), side * 59.}}};
    };
    const auto graveyard = [](double side) -> FrostbrookTrail {
        const double north = side * forward_graveyard_north;
        const double east = road_center(north) + side * forward_graveyard_offset;
        return {{{road_center(side * 57.), side * 57.}, {east - side * 9., north - side * 7.}, {east, north}}};
    };
    const auto &trails = landscape_cached("valley/landform/trails/16607", [&] { return std::array{tower(1.), tower(-1.), graveyard(1.), graveyard(-1.)}; });
    return trails;
}

std::optional<double> shelf_trail_offset(double north, bool east_bank) {
    const double length = std::abs(north);
    const auto [start, end] = shelf_trail_stations(east_bank);
    if (length <= start || length >= end)
        return {};
    const double detour = ease((length - start) / 24) * (1 - ease((length - end + 20) / 20));
    return (east_bank ? 1. : -1.) * std::copysign(1., north) * detour * (28 + 7 * std::sin(length * .024));
}

std::span<const Passage> passages() {
    // Only the ends borrow the main road. The intervening knots are absolute
    // Fermi coordinates, so these routes can cut across a bend or pass behind
    // a ridge instead of following the road at a fixed distance.
    static const auto postern = authored_landscape_table("valley/authored/passage/postern", [] { return std::array{
        road_junction(-1015), PassageKnot{-988, 34, 57.8}, PassageKnot{-965, 65, 59.},
        PassageKnot{-923, 65, 59.}, PassageKnot{-903, 54, 58.6}, road_junction(-868)}; });
    static const auto camp = authored_landscape_table("valley/authored/passage/camp", [] { return std::array{
        road_junction(-639), PassageKnot{-602, -17, 36.5}, PassageKnot{-565, -29, 39.},
        PassageKnot{-521, 2, 38.1}, PassageKnot{-491, 11, 36.6}, PassageKnot{-447, 11, 36.6},
        PassageKnot{-407, 28, 32.1}, PassageKnot{-372, 57, 25.3}, road_junction(-326)}; });
    static const auto grotto = authored_landscape_table("valley/authored/passage/grotto", [] { return std::array{
        road_junction(-170), PassageKnot{-140, 111, 12.7}, PassageKnot{-104, 61, 9.8},
        PassageKnot{-72, 5, 7.2}, PassageKnot{-43, -62, 6.3}, PassageKnot{-19, -98, 5.5},
        PassageKnot{19, -98, 5.5}, PassageKnot{57, -122, 7.9}, PassageKnot{94, -147, 10.3},
        road_junction(154)}; });
    static const auto tarn = authored_landscape_table("valley/authored/passage/tarn", [] { return std::array{
        road_junction(-126), PassageKnot{-99, 119, 11.}, PassageKnot{-65, 101, 9.6},
        PassageKnot{-35, 91, 8.4}, PassageKnot{-11, 94, 7.5}, PassageKnot{27, 94, 7.5},
        PassageKnot{64, 65, 8.8}, PassageKnot{99, -10, 10.5}, PassageKnot{133, -102, 12.5},
        road_junction(174)}; });
    static const auto ruins = authored_landscape_table("valley/authored/passage/ruins", [] { return std::array{
        road_junction(321), PassageKnot{355, -79, 20.5}, PassageKnot{396, -41, 25.4},
        PassageKnot{438, -4, 33.5}, PassageKnot{460, 0, 37.4}, PassageKnot{504, 0, 37.4},
        PassageKnot{549, 14, 39.5}, PassageKnot{586, 39, 37.9}, road_junction(630)}; });
    static const auto watergate = authored_landscape_table("valley/authored/passage/watergate", [] { return std::array{
        road_junction(882), PassageKnot{907, -35, 58.7}, PassageKnot{929, -70, 61.5},
        PassageKnot{974, -70, 61.5}, PassageKnot{991, -45, 59.6}, road_junction(1021)}; });
    const auto &routes = landscape_cached("valley/landform/routes/19111", [&] { return std::array{
        Passage{Landmark::Postern, "Cinderhold Postern", postern, -944, 4.6, 11, 18},
        Passage{Landmark::WinterCamp, "Emberpine Camp", camp, -469, 5.2, 20, 22},
        Passage{Landmark::FrostglassGrotto, "Frostglass Grotto", grotto, 0, 4.6, 10.5, 20},
        Passage{Landmark::MirrorTarn, "Mirror Tarn", tarn, 7, 4.7, 12, 19, -9.},
        Passage{Landmark::StonewakeRuins, "Stonewake Ruins", ruins, 482, 5.2, 22, 24},
        Passage{Landmark::Watergate, "Northwatch Watergate", watergate, 951, 4.6, 11, 23}}; });
    return routes;
}

PassageSection passage_section(const Passage &passage, double north) {
    const auto &knots = passage.knots;
    const auto next = std::upper_bound(knots.begin() + 1, knots.end() - 1, north,
                                      [](double n, const auto &knot) { return n < knot.north; });
    const auto &a = *(next - 1), &b = *next;
    const double run = b.north - a.north;
    const double t = std::clamp((north - a.north) / run, 0., 1.);
    const double blend = ease(t);
    return {std::lerp(a.east, b.east, blend), std::lerp(a.height, b.height, blend),
            (b.east - a.east) / run * 6. * t * (1. - t)};
}

MapRecipe pass_recipe() {
    MapRecipe map;
    map.id = "valley:rimegate";
    map.name = map_name;
    map.description = "A winding winter pass between two fortified kingdoms";
    map.radius = 1245;
    map.grass = {.74f, .82f, .88f};
    map.road_color = {.48f, .43f, .37f};
    map.water = {.25f, .49f, .64f};
    map.fog_color = {.61f, .72f, .81f};
    map.fog_density = .0027;
    map.ambient_light = 1.02;
    const double home = station_north(117);
    map.layout = TerrainLayout{{{0, home}, {0, -home}, {0, home}, {0, -home}, {0, home}}, grade, trail};
    map.layout->shallow_depth = frostbrook_wade_depth;
    map.layout->excavations = {starting_cave(0), starting_cave(1)};
    map.layout->strip = FermiStrip{road_center,
        symmetric_knots(east_limit, [](double p) { return p < 50 ? 2.5 : p < 162 ? 4. : 9.; }),
        symmetric_knots(north_limit, [](double p) {
            if (p < 15)
                return .75;
            if (p < 41 || (p > 245 && p < 321) || (p > 447 && p < 506) ||
                (p > 532 && p < 565) || (p > 919 && p < 980))
                return 2.5;
            return p < 177 ? 4. : 6.;
        })};
    return retain_landscape(std::move(map));
}

} // namespace curved::valley
