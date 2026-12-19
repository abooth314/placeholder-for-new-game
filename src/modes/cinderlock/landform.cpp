#include "modes/cinderlock/landform.hpp"
#include "modes/cinderlock/survey.hpp"
#include "modes/cinderlock/terrain_survey.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace curved::cinderlock {
namespace {
#include "modes/cinderlock/fidelity_ore.inc"
#include "modes/cinderlock/detail_floor.inc"
std::optional<double> detailed_troll_floor(double e, double v) {
    const auto &samples = landscape_cached("cinderlock/landform.cpp/samples/398", [] {
        std::map<std::array<int, 2>, double> result;
        for (const auto &p : troll_floor_cells)
            result[{int(p[0]), int(p[1])}] = p[2];
        return result;
    });
    const double x = (source_origin[0] - v / source_scale) / 4.,
                 y = (source_origin[1] - e / source_scale) / 4.;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const auto a = samples.find({i, j}), b = samples.find({i + 1, j}),
               c = samples.find({i, j + 1}), d = samples.find({i + 1, j + 1});
    if (a == samples.end() || b == samples.end() || c == samples.end() || d == samples.end())
        return {};
    return source_height(std::lerp(std::lerp(a->second, b->second, x - i),
                                   std::lerp(c->second, d->second, x - i), y - j));
}
double smooth(double a, double b, double v) {
    const double t = std::clamp((v - a) / (b - a), 0., 1.);
    return t * t * (3. - 2. * t);
}
struct GridPoint {
    int i, j;
    double x, y;
};
GridPoint cell(double east, double north) {
    const double x = (source_origin[0] - north / source_scale - survey::x0) / survey::step;
    const double y = (source_origin[1] - east / source_scale - survey::y0) / survey::step;
    const int i = std::clamp(static_cast<int>(std::floor(x)), 0, survey::nx - 2),
              j = std::clamp(static_cast<int>(std::floor(y)), 0, survey::ny - 2);
    return {i, j, std::clamp(x - i, 0., 1.), std::clamp(y - j, 0., 1.)};
}
double grid_height(const auto &values, double e, double n) {
    const auto p = cell(e, n);
    const auto at = [&](int i, int j) { return double(values[i * survey::ny + j]); };
    return source_height(std::lerp(std::lerp(at(p.i, p.j), at(p.i + 1, p.j), p.x),
                                   std::lerp(at(p.i, p.j + 1), at(p.i + 1, p.j + 1), p.x), p.y));
}
double distance(const FloorProfile &r, double e, double n, double &t) {
    const double de = r.b[0] - r.a[0], dn = r.b[1] - r.a[1];
    t = std::clamp(((e - r.a[0]) * de + (n - r.a[1]) * dn) / std::max(.0001, de * de + dn * dn), 0., 1.);
    return std::hypot(e - r.a[0] - t * de, n - r.a[1] - t * dn);
}
struct ProfileIndex {
    std::vector<FloorProfile> roads;
    std::map<std::pair<int, int>, std::vector<unsigned>> cells;
    ProfileIndex() {
        static const auto plans=authored_landscape_table("cinderlock/authored/floor-profiles", [] {
            std::vector<FloorProfile> roads;
        const auto add = [&](const auto &points, double width) {
            for (std::size_t i = 1; i < points.size(); ++i) {
                const auto &a = points[i - 1], &b = points[i];
                if (std::hypot(a.east - b.east, a.north - b.north) > .02) {
                    roads.push_back({{a.east, a.north}, {b.east, b.north}, a.height, b.height, width, false});
                }
            }
        };
        add(survey::north_stem, 5.);
        add(survey::north_west, 5.);
        add(survey::north_east, 5.);
        add(survey::east_stem, 5.);
        add(survey::east_south, 5.);
        add(survey::east_north, 5.);
        add(survey::south, 5.);
        const auto path = [&](std::initializer_list<std::array<double, 3>> source, double width) {
            std::vector<survey::Point> p;
            for (const auto &v : source) {
                const auto s = source_station(v[0], v[1]);
                p.push_back({s[0], s[1], source_height(v[2])});
            }
            add(p, width);
        };
        path({{851.57, 135.14, 328.84},
              {853.16, 158.90, 328.08},
              {842., 182., 323.8},
              {817., 191., 320.5},
              {790., 202., 319.8}},
             8.);
        path({{851.57, 135.14, 328.84},
              {830.20, 144.68, 329.09},
              {810., 153., 324.},
              {793., 166., 320.4},
              {777., 180., 319.7}},
             8.);
        path({{630.17, 230.17, 328.84},
              {635.26, 208.18, 327.97},
              {652., 193., 324.},
              {673., 183., 320.3},
              {697., 185., 319.7}},
             8.);
        path({{630.17, 230.17, 328.84},
              {652.86, 227.67, 329.},
              {673., 229., 323.7},
              {691., 221., 320.7},
              {713., 216., 320.0}},
             8.);
        path({{615.29, 79.45, 298.09}, {617., 98., 297.8}, {613.91, 119.43, 294.86}}, 5.5);
        path({{564.71, 337.22, 346.97}, {552., 360., 346.7}, {538., 377., 345.9}, {539.09, 397.32, 345.75}},
             6.);
        path({{789.71, 282.33, 355.28}, {801., 282., 350.}, {815., 283., 345.4}}, 5.5);
        path({{810.19, 36.41, 368.24}, {819., 45., 366.2}, {832., 49., 362.}}, 5.5);
        for (const auto &deck : surveyed_bridges) {
            const auto &a = deck.ends[0], &b = deck.ends[1];
            roads.push_back(
                {{a.east, a.north}, {b.east, b.north}, a.height, b.height, deck.width * .5, true});
        }
            std::array<FloorProfile,182> result;
            if(roads.size()!=result.size())throw std::runtime_error("Native floor profile authoring count changed");
            std::copy(roads.begin(),roads.end(),result.begin());return result;
        });
        roads.assign(plans.begin(),plans.end());
        for (unsigned i = 0; i < roads.size(); ++i) {
            const auto &r = roads[i];
            for (int x = int(std::floor((std::min(r.a[0], r.b[0]) - r.width - 4.) / 16));
                 x <= int(std::floor((std::max(r.a[0], r.b[0]) + r.width + 4.) / 16)); ++x)
                for (int y = int(std::floor((std::min(r.a[1], r.b[1]) - r.width - 4.) / 16));
                     y <= int(std::floor((std::max(r.a[1], r.b[1]) + r.width + 4.) / 16)); ++y)
                    cells[{x, y}].push_back(i);
        }
    }
    std::span<const unsigned> near(double e, double n) const {
        const auto found = cells.find({int(std::floor(e / 16)), int(std::floor(n / 16))});
        return found == cells.end() ? std::span<const unsigned>{} : std::span<const unsigned>{found->second};
    }
};
const ProfileIndex &profiles() {
    const auto &value = landscape_cached("cinderlock/profiles", [] { return ProfileIndex{}; });
    return value;
}
struct LiquidIndex {
    std::map<std::pair<int, int>, std::vector<const survey::Liquid *>> cells;
    LiquidIndex() {
        for (const auto &q : survey::liquids) {
            if(q.width<=0||q.width>32||(q.kind!=5&&q.kind!=7)||std::abs(q.east)>2048||std::abs(q.north)>2048)
                throw std::runtime_error("Invalid bounded Cinderlock liquid control");
            for (int e = int(std::floor((q.east - q.width) / 12)); e <= int(std::floor(q.east / 12)); ++e)
                for (int n = int(std::floor(q.north / 12)); n <= int(std::floor((q.north + q.width) / 12));
                     ++n)
                    cells[{e, n}].push_back(&q);
        }
    }
    const survey::Liquid *at(double e, double n) const {
        const auto found = cells.find({int(std::floor(e / 12)), int(std::floor(n / 12))});
        if (found == cells.end())
            return nullptr;
        for (const auto *q : found->second)
            if (e >= q->east - q->width && e <= q->east && n >= q->north && n <= q->north + q->width)
                return q;
        return nullptr;
    }
};
const LiquidIndex &liquids() {
    const auto &value = landscape_cached("cinderlock/liquids", [] { return LiquidIndex{}; });
    return value;
}
struct BridgeWaterBed {
    int x, y;
    double source_z;
};
const LandscapeTable<BridgeWaterBed> bridge_water_beds{"cinderlock/bridge_water_beds/samples"};
const LandscapeTable<double, 3> bridge_water_lattice{"cinderlock/bridge_water_beds/lattice"};
struct BridgeBedIndex {
    std::map<std::pair<int, int>, double> cells;
    std::array<double, 3> lattice{};
    BridgeBedIndex() {
        std::copy(bridge_water_lattice.begin(), bridge_water_lattice.end(), lattice.begin());
        if (!std::isfinite(lattice[0]) || !std::isfinite(lattice[1]) || !std::isfinite(lattice[2]) ||
            lattice[2] <= 0. || lattice[2] > 16.)
            throw std::runtime_error("Invalid Cinderlock bridge-water lattice");
        for (const auto &sample : bridge_water_beds) {
            if (std::abs(sample.x) > 1024 || std::abs(sample.y) > 1024 ||
                !std::isfinite(sample.source_z) || sample.source_z < 250. || sample.source_z > 335.)
                throw std::runtime_error("Invalid Cinderlock bridge-water bed sample");
            if (!cells.emplace(std::pair{sample.x, sample.y}, source_height(sample.source_z)).second)
                throw std::runtime_error("Duplicate Cinderlock bridge-water bed sample");
        }
    }
    std::optional<std::pair<double, double>> at(double east, double north) const {
        const double x = (source_origin[0] - north / source_scale - lattice[0]) / lattice[2],
                     y = (source_origin[1] - east / source_scale - lattice[1]) / lattice[2];
        if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 2048. || std::abs(y) > 2048.) return {};
        const int i = int(std::floor(x)), j = int(std::floor(y));
        const double u = x-i, v = y-j;
        double weighted = 0., total = 0.;
        for (int di = 0; di < 2; ++di) for (int dj = 0; dj < 2; ++dj) {
            const auto found = cells.find({i+di, j+dj});
            if (found == cells.end()) continue;
            const double weight = (di ? u : 1.-u) * (dj ? v : 1.-v);
            weighted += found->second * weight;
            total += weight;
        }
        if (total < 1e-8) return {};
        return std::pair{weighted / total, smooth(0., .85, total)};
    }
};
const BridgeBedIndex &bridge_beds() {
    return landscape_cached("cinderlock/bridge-water-bed-index", [] { return BridgeBedIndex{}; });
}
double height(double e, double n) {
    const auto measured = measured_floor(e, n);
    double h = measured.value_or(detailed_troll_floor(e, n).value_or(survey_floor(e, n))), nearest = 1e6,
           route_height = h, strength = 0.;
    for (const auto i : profiles().near(e, n)) {
        const auto &r = profiles().roads[i];
        double t;
        const double d = distance(r, e, n, t);
        if (d < nearest) {
            nearest = d;
            route_height = std::lerp(r.from, r.to, t);
            strength = 1. - smooth(r.width * .60, r.width + 3.5, d);
        }
    }
    h = std::lerp(h, route_height, strength);
    h = std::lerp(h, 0., 1. - smooth(12., 28., std::hypot(e, n)));
    for (const auto s : starts)
        h = std::lerp(h, source_height(328.838196), 1. - smooth(12., 21., std::hypot(e - s[0], n - s[1])));
    for (std::size_t i = 0; i < switches.size(); ++i) {
        const auto p = switches[i];
        h = std::lerp(h, source_height(i ? 320.284454 : 347.037903),
                      1. - smooth(2.8, 6., std::hypot(e - p[0], n - p[1])));
    }
    // Match independently measured deck elevations to the qualified public
    // route field over each bank approach; a height jump is not a native step.
    for (const auto &deck : surveyed_bridges) {
        const auto &a = deck.ends[0], &b = deck.ends[1];
        const double de = b.east - a.east, dn = b.north - a.north, length = std::hypot(de, dn),
                     t = ((e - a.east) * de + (n - a.north) * dn) / (length * length),
                     across = std::abs((e - a.east) * dn - (n - a.north) * de) / length,
                     beyond = std::max({-t, t - 1., 0.}) * length,
                     weight = (1. - smooth(0., 10., beyond)) *
                              (1. - smooth(deck.width * .5, deck.width * .5 + 3., across));
        h = std::lerp(h, std::lerp(a.height, b.height, std::clamp(t, 0., 1.)), weight);
    }
    // Retain the dry terminal shelf over the magma mask. Client liquid masks
    // extend beneath the bank; they do not force a high authored bed underwater.
    // The bridge is a separately supported upper storey. Road blending must
    // not replace a surveyed submerged bed with an arbitrary four-metre-deep
    // shelf; retain real bottom samples and use the old bounded fallback only
    // where the source does not resolve a submerged floor.
    // Fade back to the bank at each end: the liquid mask extends under the
    // approach, but its deep bed must not cut a vertical step into the track.
    double bridge_bed_weight = 0.;
    for (const auto &deck : surveyed_bridges) {
        const auto &a = deck.ends[0], &b = deck.ends[1];
        const double de = b.east - a.east, dn = b.north - a.north, length = std::hypot(de, dn),
                     t = ((e - a.east) * de + (n - a.north) * dn) / (length * length),
                     across = std::abs((e - a.east) * dn - (n - a.north) * de) / length,
                     end_distance = std::min(t, 1. - t) * length;
        bridge_bed_weight = std::max(bridge_bed_weight,
                                     smooth(0., 8., end_distance) * (1. - smooth(6.5, 9.5, across)));
    }
    if (bridge_bed_weight > 0.) {
        const auto *liquid = liquids().at(e, n);
        const double surface = liquid && liquid->kind == 5 ? liquid->height : water_plane;
        const auto measured = measured_floor(e, n);
        const double coarse = survey_floor(e, n);
        double bed = std::min(h, surface - 4.);
        if (liquid && liquid->kind == 5 && measured && *measured < surface - .05)
            bed = *measured;
        else if (liquid && liquid->kind == 5 && surveyed_floor(e, n) && coarse < surface - 2.)
            bed = coarse;
        if (liquid && liquid->kind == 5)
            if (const auto sample = bridge_beds().at(e, n))
                bed = std::lerp(bed, sample->first, sample->second);
        h = std::lerp(h, bed, bridge_bed_weight);
    }
    const auto troll = source_station(770., 540.);
    h = std::lerp(h, source_height(359.3), 1. - smooth(14., 24., std::hypot(e - troll[0], n - troll[1])));
    // The source gate shelves end above the covered corridors. The older
    // start-road grades smoothed that roughly eight-metre change into a ramp
    // and put the passage itself on the wrong storey. Keep the lower sampled
    // floor beyond each lip, blending only at the outside end and shoulders.
    // The excavations below still own the air/roof and the gallery owns the
    // independent lower support.
    for (const auto &c : covered_routes) {
        const auto a = source_station(c.entrance[0], c.entrance[1]), b = source_station(c.exit[0], c.exit[1]);
        const double de = b[0] - a[0], dn = b[1] - a[1], length = std::hypot(de, dn);
        const double along = ((e - a[0]) * de + (n - a[1]) * dn) / length;
        const double across = std::abs((e - a[0]) * dn - (n - a[1]) * de) / length;
        const double weight = smooth(-3., -2., along) * (1. - smooth(length, length + 9., along)) *
                              (1. - smooth(3.6, 5.5, across));
        const double floor = std::lerp(source_height(c.entrance[2]), source_height(c.exit[2]),
                                       std::clamp(along / length, 0., 1.));
        h = std::lerp(h, floor, weight);
    }
    for (const auto &c : covered_routes) {
        const auto a = source_station(c.entrance[0], c.entrance[1]), b = source_station(c.exit[0], c.exit[1]);
        FloorProfile p{a, b, source_height(c.entrance[2]), source_height(c.exit[2]), 5.};
        double t;
        const double d = distance(p, e, n, t),
                     weight = (1. - smooth(4.1, 8., d)) * smooth(0., .17, t) * (1. - smooth(.83, 1., t));
        h = std::lerp(h, std::lerp(p.from, p.to, t) + 15., weight);
    }
    return h;
}
bool inside(double e, double n) {
    if (liquids().at(e, n) || surveyed_floor(e, n) || detailed_troll_floor(e, n))
        return true;
    for (const auto i : profiles().near(e, n)) {
        double t;
        if (distance(profiles().roads[i], e, n, t) < profiles().roads[i].width + 1.)
            return true;
    }
    return false;
}
double trail(double e, double n) {
    double nearest = 1e6;
    for (const auto i : profiles().near(e, n)) {
        double t;
        nearest = std::min(nearest, distance(profiles().roads[i], e, n, t));
    }
    return 1. - smooth(2., 8., nearest);
}
std::vector<double> stations(double a, double b, double spacing) {
    std::vector<double> values;
    for (double i = a; i <= b + .01; i += spacing)
        values.push_back(i);
    return values;
}
} // namespace
std::span<const FloorProfile> floor_profiles() {
    return profiles().roads;
}
double sampled_terrain_height(double east, double north) {
    return height(east, north);
}
double survey_floor(double e, double n) {
    return grid_height(survey::floor_z, e, n);
}
double survey_ceiling(double e, double n) {
    return grid_height(survey::ceiling_z, e, n);
}
bool surveyed_floor(double e, double n) {
    const double x = source_origin[0] - n / source_scale, y = source_origin[1] - e / source_scale;
    if (x < survey::x0 || x > survey::x0 + (survey::nx - 1) * survey::step || y < survey::y0 ||
        y > survey::y0 + (survey::ny - 1) * survey::step)
        return false;
    const auto p = cell(e, n);
    return survey::floor_mask[(p.i + (p.x > .5)) * survey::ny + p.j + (p.y > .5)] != 0;
}
double liquid_surface(double e, double n) {
    const auto *q = liquids().at(e, n);
    return q ? q->height : water_plane;
}
int liquid_kind(double e, double n) {
    const auto *q = liquids().at(e, n);
    return q ? q->kind : 0;
}
std::optional<double> bridge_height(double e, double n, double reach) {
    double nearest = 1e6, value = 0.;
    for (const auto i : profiles().near(e, n)) {
        const auto &r = profiles().roads[i];
        if (!r.bridge)
            continue;
        const double de = r.b[0] - r.a[0], dn = r.b[1] - r.a[1];
        const double along = ((e - r.a[0]) * de + (n - r.a[1]) * dn) / (de * de + dn * dn);
        if (along < 0. || along > 1.)
            continue;
        double t;
        const double d = distance(r, e, n, t);
        if (d < nearest) {
            nearest = d;
            value = std::lerp(r.from, r.to, t);
        }
    }
    return nearest < reach ? std::optional<double>{value} : std::nullopt;
}
bool in_slag(Station p) {
    return liquid_kind(p[0], p[1]) == 7;
}
double heading(const h3::Space &space, h3::Vec from, h3::Vec toward) {
    const auto base = space.ground(from), direction = space.log(base, space.ground(toward));
    const auto axes = space.frame(base);
    return std::atan2(space.dot(direction, axes.east), space.dot(direction, axes.north));
}
double source_heading(const h3::Space &space, Station site, double source_radians) {
    const auto from = space.from_fermi(site[0], site[1]);
    const auto toward =
        space.from_fermi(site[0] - .01 * std::sin(source_radians), site[1] - .01 * std::cos(source_radians));
    return heading(space, from, toward);
}
MapRecipe field_recipe() {
    MapRecipe recipe;
    recipe.id = session_id;
    recipe.name = title;
    recipe.description = "Escort three ore carts through the reconstructed Silvershard cavern.";
    recipe.radius = 800.;
    recipe.curvature_radius = curvature;
    recipe.rivers = 1;
    recipe.water_level = water_plane;
    recipe.grass = {.32f, .305f, .33f};
    recipe.road_color = {.37f, .36f, .385f};
    recipe.water = {.045f, .205f, .29f};
    recipe.fog_color = {.15f, .205f, .29f};
    recipe.fog_density = .0020;
    recipe.ambient_light = .94;
    recipe.underground_light = .82;
    recipe.generate_scenery = false;
    recipe.generated_homes = starts.size();
    auto chart_v = stations(-270., 470., 3.8);
    for (auto &v : chart_v)
        v = -v;
    std::reverse(chart_v.begin(), chart_v.end());
    TerrainLayout layout{
        .homes = {starts.begin(), starts.end()},
        .height = height,
        .trail = trail,
        .strip = FermiStrip{[](double) { return 0.; }, stations(-470., 210., 3.8), std::move(chart_v)},
        .shallow_depth = [](double, double) { return 1.04; },
        // The northern pools and the southwest waterfall pocket are separate
        // source liquid groups, even though both use the same water type.
        .water_region = [](double e, double n) {
            if (liquid_kind(e, n) != 5)
                return 0.;
            return source_origin[0] - n / source_scale < 700. ? 2. : 1.;
        },
        .water_elevation = liquid_surface,
        .grass_blades = false,
        .inside_boundary = inside,
        .ground_rim = [](double e, double n) { return inside(e, n) ? 1. : -1.; },
        .mineral_ground = true,
        .surface_color =
            [](double e, double v, double, bool wet, bool, std::array<float, 3> color) {
                const auto &ore = landscape_cached("cinderlock/ore", [] { return std::set<std::array<int, 2>>(ore_material_cells.begin(), ore_material_cells.end()); });
                const double x = source_origin[0] - v / source_scale, y = source_origin[1] - e / source_scale;
                if (!wet && ore.contains({int(std::lround(x / 6.)), int(std::lround(y / 6.))}))
                    return std::array{.215f, .175f, .245f};
                return color;
            },
        .surface_grids = terrain_surface_grids(),
        .render_ground = false};
    const h3::Space space(curvature);
    for (const auto &c : covered_routes) {
        const auto from = source_station(c.entrance[0], c.entrance[1]),
                   to = source_station(c.exit[0], c.exit[1]);
        const auto a = space.from_fermi(from[0], from[1], source_height(c.entrance[2]));
        const auto b = space.from_fermi(to[0], to[1], source_height(c.exit[2]));
        const auto center = space.interpolate(a, b, .5);
        const auto site = space.fermi(center);
        const double yaw = heading(space, center, b);
        const double half = space.dist(a, b) * .5;
        const std::array bounds{-4.4, 4.4, -half - 3., half + 3.};
        layout.excavations.push_back({site,
                                      yaw,
                                      {.bounds = bounds,
                                       .opening = {-4.3, 4.3, -half - 3., -half + 3.},
                                       .bottom = -7.,
                                       .ceiling = 11.}});
        layout.excavations.push_back({site,
                                      yaw + std::numbers::pi,
                                      {.bounds = bounds,
                                       .opening = {-4.3, 4.3, -half - 3., -half + 3.},
                                       .bottom = -7.,
                                       .ceiling = 11.}});
    }
    // These are conservative bank-to-bank domains. Only the independently
    // supported decks add actual route edges in World navigation.
    for (const auto &deck : surveyed_bridges) {
        const auto &p = deck.ends[0], &q = deck.ends[1];
        const auto a = space.from_fermi(p.east, p.north), b = space.from_fermi(q.east, q.north);
        const auto direction = space.log(a, b);
        const double length = space.norm(direction);
        layout.structure_portals.push_back(
            {space.exp(a, direction * (-7. / length)), space.exp(a, direction * (1. + 7. / length))});
    }
    layout.structure_portals.push_back(
        {space.from_fermi(starts[0][0], starts[0][1]), space.from_fermi(-6., -12.)});
    layout.structure_portals.push_back(
        {space.from_fermi(starts[1][0], starts[1][1]), space.from_fermi(3., 12.)});
    for (const auto &q : survey::liquids) {
        if (q.kind != 5)
            continue;
        const auto a = space.from_fermi(q.east - q.width, q.north), b = space.from_fermi(q.east, q.north),
                   c = space.from_fermi(q.east, q.north + q.width),
                   d = space.from_fermi(q.east - q.width, q.north + q.width);
        layout.liquid_triangles.push_back({{a, b, c}, q.height});
        layout.liquid_triangles.push_back({{a, c, d}, q.height});
    }
    recipe.layout = std::move(layout);
    return retain_landscape(std::move(recipe));
}
} // namespace curved::cinderlock
