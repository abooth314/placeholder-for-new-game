#include "world/terrain.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <string_view>

namespace curved {
namespace {
constexpr double site_height = 4;
constexpr double foundation_clearance = .075;
constexpr double full_size_globe_radius = 80;

struct Hills {
    double east, north, diagonal, wave, diagonal_wave, ridge, width;
};
constexpr Hills hills(bool rolling) {
    return rolling ? Hills{.042, .036, .038, .44, .34, 7., 200.} : Hills{.09, .07, .12, .24, .18, 11., 15.};
}
double hill_height(Hills recipe, double relief, double phase, double u, double v) {
    return 2 +
           relief *
               (.55 + recipe.wave * std::sin(u * recipe.east + phase) * std::cos(v * recipe.north - phase) +
                recipe.diagonal_wave * std::cos((u + v) * recipe.diagonal));
}
double ridge_height(Hills recipe, double east, double north) {
    return recipe.ridge * std::exp(-(east * east + north * north) / recipe.width);
}
double raised_terrace(double height, double level) {
    const double terrace = level + .50;
    constexpr double softness = .46;
    const double overlap = std::max(0., softness - std::abs(height - terrace));
    return std::max(height, terrace) + overlap * overlap / (4 * softness);
}

double eased(double value) {
    const double t = std::clamp(value, 0., 1.);
    return t * t * (3 - 2 * t);
}
double foundation_height(const MapRecipe &recipe, const h3::Space &space) {
    if (recipe.closed_ground && recipe.rivers && recipe.water_level)
        return site_height + 1.7 * std::clamp((36 - space.radius()) / 16, 0., 1.);
    return site_height;
}
} // namespace

bool ExcavationRecipe::valid() const {
    const auto [x0, x1, z0, z1] = bounds;
    const auto [left, right, back, front] = opening;
    const bool valid_opening = open_to_surface ? x0 <= left && left + .4 < right && right <= x1 &&
                                                     z0 <= back && back + .4 < front && front <= z1
                                               : ceiling.has_value();
    return bottom >= -12 && bottom <= -.5 && (!ceiling || (*ceiling >= bottom + 1. && *ceiling <= 12.)) &&
           std::hypot(std::max(std::abs(x0), std::abs(x1)), std::max(std::abs(z0), std::abs(z1))) <=
               (ceiling ? 40. : 27.) &&
           x1 - x0 > .4 && z1 - z0 > .4 && valid_opening;
}
double MapRecipe::playable_radius(const h3::Space &space) const {
    const double L = space.radius();
    if (space.spherical() && closed_ground)
        return std::numbers::pi * L;
    return 2 * L * space.inverse_sine(std::sqrt(area_scale) * space.sine(radius / (2 * L)));
}
Terrain::Terrain(MapRecipe recipe, std::uint32_t seed, double radius, int grid)
    : space_(recipe.geometry == h3::Geometry::Spherical ? recipe.curvature_radius : radius, recipe.geometry),
      recipe_(std::move(recipe)), seed_(seed), grid_(grid), playable_radius_(recipe_.playable_radius(space_)),
      extent_(recipe_.closed_ground ? 1 : space_.chart_extent(playable_radius_)),
      phase_((seed % 10007) * .000628),
      feature_scale_(recipe_.closed_ground ? std::min(1., space_.radius() / full_size_globe_radius) : 1.) {
    const bool authored_strip = recipe_.layout && recipe_.layout->strip;
    const double radius_limit = space_.spherical()                           ? spherical_map_radius_ratio
                                : (recipe_.area_scale > 1 || authored_strip) ? 4.9
                                                                             : 3.5;
    if (grid_ < 17 || grid_ > 129 || !std::isfinite(playable_radius_) || playable_radius_ <= 0 ||
        recipe_.area_scale < 1 || recipe_.area_scale > max_terrain_area_scale ||
        (recipe_.water_level && (!std::isfinite(*recipe_.water_level) ||
                                 (recipe_.layout && recipe_.layout->water_elevation
                                      ? std::abs(*recipe_.water_level) > space_.radius()
                                      : !(*recipe_.water_level >= 1 && *recipe_.water_level <= 2.6)))) ||
        (recipe_.closed_ground && (!space_.spherical() || space_.radius() < minimum_closed_sphere_radius)) ||
        (!recipe_.closed_ground &&
         (playable_radius_ / space_.radius() > radius_limit ||
          (space_.spherical() && !(recipe_.radius / space_.radius() <= spherical_map_radius_ratio)))))
        throw std::invalid_argument("Terrain sampling outside supported domain");
    const double home_radius = recipe_.closed_ground ? playable_radius_ * .5
                               : recipe_.keep_ring_fraction > 0
                                   ? playable_radius_ * recipe_.keep_ring_fraction
                                   : std::min(46.2, recipe_.radius * .66);
    if (recipe_.layout && (!recipe_.layout->height || !recipe_.layout->trail || recipe_.closed_ground))
        throw std::invalid_argument("Invalid authored terrain fields");
    if (recipe_.layout && recipe_.layout->suspended_land &&
        (!recipe_.layout->suspended_land->rim || !recipe_.layout->suspended_land->thickness))
        throw std::invalid_argument("Suspended land needs a rim and thickness field");
    if (recipe_.layout) {
        if (recipe_.layout->surface_detail_passes < 1 || recipe_.layout->surface_detail_passes > 8)
            throw std::invalid_argument("Authored render refinement pass budget is outside 1..8");
        if (recipe_.layout->liquid_triangles.size() > 65536 || recipe_.layout->structure_portals.size() > 64)
            throw std::invalid_argument("Authored water or structure portal budget exceeded");
        std::size_t surface_samples = 0;
        if (recipe_.layout->surface_grids.size() > 16384)
            throw std::invalid_argument("Authored surface grid budget exceeded");
        for (const auto &grid : recipe_.layout->surface_grids) {
            const std::size_t count = std::size_t(grid.columns) * grid.rows;
            surface_samples += count;
            if (grid.columns < 2 || grid.rows < 2 || grid.columns > 129 || grid.rows > 129 ||
                count != grid.samples.size() || grid.cells.size() != (grid.columns - 1) * (grid.rows - 1) ||
                grid.paint.size() != count || grid.palette.empty() || grid.palette.size() > 32 ||
                !std::isfinite(grid.a0 + grid.b0 + grid.da + grid.db + grid.depth_origin + grid.quantum) ||
                std::abs(grid.da) < .001 || std::abs(grid.db) < .001 || !(grid.quantum > 0.) ||
                !std::isfinite(grid.pattern_width + grid.pattern_height) ||
                !(grid.pattern_width > 0.) || !(grid.pattern_height > 0.))
                throw std::invalid_argument("Invalid authored surface grid");
            if (static_cast<unsigned>(grid.axis) > 2)
                throw std::invalid_argument("Invalid authored surface axis");
            for (const auto &paint : grid.palette) {
                if (static_cast<unsigned>(paint.finish) > 3)
                    throw std::invalid_argument("Invalid authored surface finish");
                for (const auto color : paint.color)
                    if (!std::isfinite(color) || color < 0.f || color > 1.f)
                        throw std::invalid_argument("Invalid authored surface color");
            }
            for (std::size_t i = 0; i < count; ++i)
                if (grid.samples[i] != TerrainSurfaceGrid::missing && grid.paint[i] >= grid.palette.size())
                    throw std::invalid_argument("Authored surface paint outside palette");
            for (const auto cell : grid.cells)
                if (cell != 0 && cell != 1 && cell != 2 && cell != 3 && cell != 4 && cell != 8 && cell != 12)
                    throw std::invalid_argument("Invalid authored surface cell pattern");
        }
        if (surface_samples > 2000000)
            throw std::invalid_argument("Authored surface sample budget exceeded");
        for (const auto &face : recipe_.layout->liquid_triangles) {
            if (!std::isfinite(face.level) || std::abs(face.level) > space_.radius())
                throw std::invalid_argument("Invalid authored liquid elevation");
            if (face.vertex_levels)
                for (const double level : *face.vertex_levels)
                    if (!std::isfinite(level) || std::abs(level) > space_.radius())
                        throw std::invalid_argument("Invalid authored liquid vertex elevation");
            for (const auto base : face.bases)
                if (!space_.valid(base) || std::abs(base.y) > 1e-10)
                    throw std::invalid_argument("Authored liquid requires native ground points");
        }
    }
    if (recipe_.crypt)
        build_crypt_passages();
    if (recipe_.layout && recipe_.layout->strip) {
        const auto &strip = *recipe_.layout->strip;
        const auto valid_axis = [](const std::vector<double> &axis) {
            return axis.size() >= 2 && axis.size() <= 1025 &&
                   std::all_of(axis.begin(), axis.end(), [](double p) { return std::isfinite(p); }) &&
                   std::adjacent_find(axis.begin(), axis.end(), std::greater_equal<double>{}) == axis.end();
        };
        if (!strip.center || space_.spherical() || recipe_.area_scale != 1 || !valid_axis(strip.east) ||
            !valid_axis(strip.north) || strip.east.size() * strip.north.size() > 80000)
            throw std::invalid_argument("Invalid authored Fermi lattice");
        const double radius = space_.radius();
        strip_atlas_extent_ = (strip.north.back() - strip.north.front()) * .5;
        for (const double north : strip.north) {
            const double center = strip.center(north);
            const double east =
                std::max(std::abs(center + strip.east.front()), std::abs(center + strip.east.back()));
            if (!(std::cosh(east / radius) * std::cosh(north / radius) <=
                  std::cosh(playable_radius_ / radius)))
                throw std::invalid_argument("Authored Fermi lattice exceeds the map radius");
            strip_atlas_extent_ = std::max(strip_atlas_extent_, east);
        }
    }
    const auto &sites = recipe_.layout ? recipe_.layout->homes : recipe_.home_sites;
    const auto home_count = sites.empty() ? recipe_.generated_homes : sites.size();
    if (home_count > max_factions)
        throw std::invalid_argument("Too many deployment sites");
    const bool compact = feature_scale_ < 1;
    const bool generated_globe = compact && sites.empty() && home_count == default_faction_count;
    const bool moor_keeps = generated_globe && recipe_.crypt && space_.radius() < 40;
    const bool tight_moor = moor_keeps && recipe_.id == "core:hollow_moor" && space_.radius() < 24;
    const bool polar_keep = generated_globe && space_.radius() < 25;
    // On the tightest Moors, turn the wards around the three surface exits
    // and the two buried routes. Angles are native radians about the origin.
    constexpr std::array<std::array<double, 3>, default_faction_count> moor_formation{{
        {2.03, 1.16, 1.60},
        {1.521, 2.327, 1.652},
        {1.224, 3.763, .277},
        {1.745, 5.227, 3.504},
        {2.781, 3.183, 1.565},
    }};
    constexpr std::array<std::array<double, 3>, default_faction_count> tight_formation{{
        {1.866, 1.115, 1.369},
        {1.562, 2.462, 1.190},
        {1.224, 3.763, .277},
        {1.827, -1.19119, 3.966},
        {2.863, -3.055, 1.488},
    }};
    const auto &formation = tight_moor ? tight_formation : moor_formation;
    homes_.resize(home_count);
    home_bases_.reserve(home_count);
    home_yaws_.reserve(home_count);
    for (std::size_t team = 0; team < home_count; ++team) {
        h3::Vec base;
        if (!sites.empty())
            base = space_.from_fermi(sites[team][0] * feature_scale_, sites[team][1] * feature_scale_);
        else if (recipe_.layout)
            base = h3::origin();
        else if (moor_keeps)
            base = space_.point(formation[team][0] * space_.radius(), formation[team][1]);
        else if (polar_keep)
            base = team == 4 ? space_.point(playable_radius_ - 1.5, std::numbers::pi)
                             : space_.point(home_radius, (team + .5) * std::numbers::pi / 2);
        else
            base = space_.point(home_radius, faction_angle(static_cast<int>(team), home_count));
        if (!space_.valid(base) || space_.dist(h3::origin(), base) >= playable_radius_)
            throw std::invalid_argument("Deployment site outside the supported ground");
        home_bases_.push_back(base);
        home_yaws_.push_back(moor_keeps ? formation[team][2] : std::atan2(-base.x, -base.z));
    }
    const double keep_scale = recipe_.keep_scale;
    if (recipe_.generate_scenery) {
        structure_sites_.resize(2 * home_count);
        house_sites_.resize(3 * home_count);
        for (std::size_t team = 0; team < home_count; ++team) {
            const auto home = home_bases_[team];
            const double yaw = home_yaws_[team];
            for (int side = 0; side < 2; ++side)
                structure_sites_[team * 2 + side] =
                    space_.ground(space_.offset(home, (side ? 19 : -19) * keep_scale, 0, -1, yaw));
            for (int house = 0; house < 3; ++house)
                house_sites_[team * 3 + house] = space_.ground(
                    space_.offset(home, (house - 1) * 11.5 * keep_scale, 0, -24 * keep_scale, yaw));
        }
    }
    const bool expanded_sites = !recipe_.layout && (recipe_.area_scale > 1 || recipe_.closed_ground) &&
                                playable_radius_ >= 110 * feature_scale_;
    const bool disperse_sites = recipe_.generate_scenery && expanded_sites &&
                                (recipe_.keep_ring_fraction > 0 || recipe_.closed_ground);
    struct SiteSpacing {
        h3::Vec base;
        double edge;
        std::optional<h3::Frame> keep = std::nullopt;
        double entrance_priority = 1;
    };
    std::vector<SiteSpacing> reserved;
    std::vector<h3::Vec> candidates;
    if (compact) {
        // Cover both hemispheres with a deterministic equal-area lattice.
        // Prefer the original location, then find the closest suitable pad.
        constexpr int count = 1024;
        constexpr double golden_angle = 2.399963229728653;
        candidates.reserve(count);
        for (int i = 0; i < count; ++i) {
            const double t = 1 - 2. * (i + .5) / count;
            candidates.push_back(space_.point(space_.radius() * std::acos(t), golden_angle * i));
        }
        for (std::size_t i = 0; i < home_bases_.size(); ++i) {
            const auto base = home_bases_[i];
            reserved.push_back({base, 10.10 * keep_scale, space_.frame(base, home_yaws_[i])});
            for (double station : {10., 12.5})
                for (double side : {-1., 1.}) {
                    const auto gate = space_.offset(base, 0, 0, side * station * keep_scale, home_yaws_[i]);
                    reserved.push_back({gate, 1.25, std::nullopt, 2.5});
                }
        }
        for (const auto &room : crypt_passages_) {
            if (room.room == CryptRoom::Ramp) {
                for (double z : {1., 5., 9., 14.5})
                    reserved.push_back({crypt_ramp_base(room, {0, z}), z > 13 ? 3.2 : 2.5, std::nullopt, 5});
            } else {
                const double span = room.room == CryptRoom::Branch ? 13 : 4.5;
                for (double fraction : {-1., -.5, 0., .5, 1.}) {
                    const auto along = space_.offset(room.position, 0, 0, span * fraction, room.yaw);
                    reserved.push_back({space_.ground(along), 2.15, std::nullopt, 5});
                }
            }
        }
    }
    const auto clearance = [&](h3::Vec base, double edge) {
        double room = 50.;
        for (const auto &other : reserved) {
            const double distance = space_.dist(base, other.base);
            if (!other.keep) {
                const double gap = distance - other.edge - edge;
                room = std::min(room, gap < 0 ? gap * other.entrance_priority : gap);
            } else if (distance < std::sqrt(2.) * other.edge + edge + 2.) {
                const auto shift = space_.log(other.base, base);
                const double x = std::abs(space_.dot(shift, other.keep->east)) - other.edge;
                const double z = std::abs(space_.dot(shift, other.keep->north)) - other.edge;
                const double outside = std::hypot(std::max(0., x), std::max(0., z));
                room = std::min(room, outside + std::min(0., std::max(x, z)) - edge);
            }
        }
        return room;
    };
    const auto compact_site = [&](h3::Vec preferred, double edge,
                                  bool required = false) -> std::optional<h3::Vec> {
        if (clearance(preferred, edge) >= 0) {
            reserved.push_back({preferred, edge});
            return preferred;
        }
        std::optional<h3::Vec> best;
        double score = -std::numeric_limits<double>::infinity();
        for (const auto base : candidates) {
            const double room = clearance(base, edge);
            if (room < -1.1 && !required)
                continue;
            const double quality = 18 * std::min(room, 0.) - space_.dist(preferred, base);
            if (quality > score) {
                score = quality;
                best = base;
            }
        }
        if (best)
            reserved.push_back({*best, edge});
        return best;
    };
    if (recipe_.buildings.size() > max_building_sites)
        throw std::invalid_argument("Too many building sites");
    struct BuildingPose {
        std::string_view visual;
        double radial, angle, yaw;
    };
    // Turn the landmarks' doors and excavation openings into the clear
    // pockets between the compact keep formation and crypt approaches.
    constexpr BuildingPose tight_moor_buildings[]{
        {"core:hearth_inn", .97036, .73933, 3.44619},
        {"core:river_forge", .87537, -.79502, .26460},
        {"core:road_shrine", .60563, 2.28573, 2.66239},
    };
    std::vector<h3::Vec> building_bases;
    for (auto &building : recipe_.buildings) {
        const auto pose =
            std::ranges::find(tight_moor_buildings, std::string_view(building.visual), &BuildingPose::visual);
        if (tight_moor && pose != std::end(tight_moor_buildings)) {
            const auto base = space_.point(pose->radial * space_.radius(), pose->angle);
            building.yaw = pose->yaw;
            building_bases.push_back(base);
            reserved.push_back({base, building.pad_radius - 1.});
            continue;
        }
        const auto authored =
            space_.from_fermi(building.site[0] * feature_scale_, building.site[1] * feature_scale_);
        building_bases.push_back(compact ? *compact_site(authored, building.pad_radius - 1., true)
                                         : authored);
    }
    if (compact && recipe_.generate_scenery) {
        // Keep entrances and pads clear even if the globe has room for only
        // some of the repeated village and outpost buildings.
        const h3::Vec pole{-1, 0, 0, 0};
        beacon_ = clearance(pole, 9) >= 0;
        if (beacon_)
            reserved.push_back({pole, 9});
        if (!house_sites_.empty())
            house_sites_.front() = compact_site(*house_sites_.front(), 7.45);
        for (std::size_t team = 0; team < home_count; ++team)
            for (int side = 0; side < 2; ++side)
                structure_sites_[team * 2 + side] = compact_site(*structure_sites_[team * 2 + side], 9.1);
        for (std::size_t i = 1; i < house_sites_.size(); ++i)
            house_sites_[i] = compact_site(*house_sites_[i], 7.45);
    } else {
        beacon_ = recipe_.closed_ground && recipe_.generate_scenery;
    }
    if (disperse_sites && !compact) {
        for (const auto base : home_bases_)
            reserved.push_back({base, 18 * keep_scale});
        for (const auto &base : house_sites_)
            reserved.push_back({*base, 8});
        for (std::size_t i = 0; i < building_bases.size(); ++i)
            reserved.push_back({building_bases[i], recipe_.buildings[i].pad_radius});
    }
    const auto spaced_site = [&](double fraction, double angle, double edge) {
        auto best = space_.point(playable_radius_ * fraction, angle);
        double best_score = -std::numeric_limits<double>::infinity();
        for (double ring : {0., -.06, .06, -.12, .12})
            for (double turn : {0., -.17, .17, -.32, .32}) {
                const double band =
                    std::clamp(fraction + ring, .23, 1 - (edge + 6 * feature_scale_) / playable_radius_);
                const auto candidate = space_.point(playable_radius_ * band, angle + turn);
                double clearance = 26 * feature_scale_;
                for (const auto &other : reserved)
                    clearance = std::min(clearance, space_.dist(other.base, candidate) - other.edge - edge);
                const double score = clearance - feature_scale_ * (24 * std::abs(ring) + 8 * std::abs(turn));
                if (score > best_score) {
                    best_score = score;
                    best = candidate;
                }
            }
        reserved.push_back({best, edge});
        return best;
    };
    if (disperse_sites && !compact)
        for (std::size_t team = 0; team < home_count; ++team) {
            const double angle = home_angle(static_cast<int>(team));
            structure_sites_[team * 2] = spaced_site(team % 2 ? .50 : .43, angle + .43, 13);
            structure_sites_[team * 2 + 1] = spaced_site(team % 2 ? .79 : .86, angle - .38, 13);
        }
    const double plinth = foundation_height(recipe_, space_);
    const double normal = plinth / space_.radius();
    const double tangent = space_.sine(normal) / space_.cosine(normal);
    auto pad = [&](h3::Vec base, double flat, double edge, bool foundation = false,
                   bool building_site = false) {
        const double bound = edge / space_.radius();
        pads_.push_back({base, space_.chart_ground(base), flat, edge, bound * bound, plinth,
                         foundation ? tangent : 0, building_site});
    };
    const bool large_keeps = recipe_.keep_scale > 1;
    if (recipe_.generate_scenery && !recipe_.layout) {
        for (const auto base : home_bases_)
            pad(base, (large_keeps ? 14 : 12) * recipe_.keep_scale,
                (large_keeps ? 20 : 18) * recipe_.keep_scale, large_keeps);
        for (const auto &base : structure_sites_)
            if (base)
                pad(*base, disperse_sites ? 9.25 : 7, disperse_sites ? 13 : 10, compact);
        if (large_keeps || compact)
            for (const auto &base : house_sites_)
                if (base)
                    pad(*base, 7.5, 11.5, compact);
    }
    if (beacon_)
        pad({-1, 0, 0, 0}, 12, 20, compact);
    const auto excavate = [&](h3::Vec position, double yaw, double scale, const ExcavationRecipe &source) {
        if (!source.valid())
            throw std::invalid_argument("Invalid terrain excavation");
        const auto base = space_.ground(position);
        auto local = source;
        for (auto &edge : local.bounds)
            edge *= scale;
        for (auto &edge : local.opening)
            edge *= scale;
        local.bottom *= scale;
        if (local.ceiling)
            *local.ceiling *= scale;
        const auto [x0, x1, z0, z1] = local.bounds;
        const double reach =
            std::hypot(std::max(std::abs(x0), std::abs(x1)), std::max(std::abs(z0), std::abs(z1)));
        const double angle = std::min(std::numbers::pi, reach / space_.radius());
        const double ground_reach =
            space_.spherical() ? space_.radius() * std::atan2(std::sin(angle),
                                                              space_.normal_scale(position) * std::cos(angle))
                               : reach;
        excavations_.push_back({base, position, space_.frame(base, yaw), local, ground_reach,
                                space_.distance_limit(ground_reach + .01)});
        return reach;
    };
    if (recipe_.generate_scenery && recipe_.keep_cellar)
        for (std::size_t i = 0; i < home_count; ++i)
            excavate(keep_position(static_cast<int>(i)), home_yaws_[i], keep_scale,
                     recipe_.keep_cellar->excavation);
    for (std::size_t index = 0; index < recipe_.buildings.size(); ++index) {
        const auto &building = recipe_.buildings[index];
        const auto base = building_bases[index];
        if (!space_.valid(base) || !std::isfinite(building.yaw) ||
            !(building.pad_radius >= 6 && building.pad_radius <= 30) ||
            (!recipe_.closed_ground &&
             space_.dist(h3::origin(), base) + building.pad_radius >= playable_radius_))
            throw std::invalid_argument("Building pad outside the supported ground");
        if (building.excavation &&
            excavate(space_.lift(base, plinth), building.yaw, 1, *building.excavation) + .5 >
                building.pad_radius)
            throw std::invalid_argument("Building pad does not cover its excavation");
        for (std::size_t i = 0; i < building_sites_.size(); ++i)
            if (space_.dist(space_.ground(building_sites_[i]), base) <
                std::max(building.pad_radius, recipe_.buildings[i].pad_radius))
                throw std::invalid_argument("Building sites overlap");
        pad(base, building.pad_radius, building.pad_radius + 8, true, true);
        building_sites_.push_back(space_.lift(base, plinth));
    }
    if (recipe_.layout)
        for (const auto &placement : recipe_.layout->excavations) {
            if (!std::isfinite(placement.scale) || placement.scale < .05 || placement.scale > 16.)
                throw std::invalid_argument("Invalid terrain excavation scale");
            const auto [east, north, height] = placement.site;
            const auto position = space_.from_fermi(east, north, height);
            if (space_.dist(h3::origin(), space_.ground(position)) +
                    excavate(position, placement.yaw, placement.scale, placement.cut) >=
                playable_radius_)
                throw std::invalid_argument("Terrain excavation outside the supported ground");
        }
    if (recipe_.area_scale > 1 || recipe_.closed_ground) {
        if (expanded_sites)
            crossings_ = {-91., -57., -23., 0., 23., 57., 91.};
        if (expanded_sites && recipe_.generate_scenery) {
            constexpr std::array bands{.64, .35, .78, .59, .81};
            for (std::size_t team = 0; team < home_count; ++team) {
                const double angle = home_angle(static_cast<int>(team));
                const auto preferred =
                    space_.point(playable_radius_ * (disperse_sites ? bands[team % bands.size()] : .77),
                                 angle + (disperse_sites ? .12 : .19));
                const auto site = compact          ? compact_site(preferred, 15.5)
                                  : disperse_sites ? spaced_site(bands[team % bands.size()], angle + .12, 19)
                                                   : preferred;
                if (site) {
                    frontier_sites_.push_back(*site);
                    pad(*site, 17, 24, compact);
                }
            }
        }
        for (auto &crossing : crossings_)
            crossing *= feature_scale_;
        if (compact) {
            std::vector<double> separated{0};
            for (double crossing : crossings_)
                if (crossing >= separated.back() + 7.25)
                    separated.push_back(crossing);
            const auto count = separated.size();
            for (std::size_t i = count; i > 1; --i)
                separated.push_back(-separated[i - 1]);
            std::sort(separated.begin(), separated.end());
            crossings_ = std::move(separated);
        }
        build_rings();
        if (recipe_.crypt)
            clip_crypt_openings();
        // The original inner terrain sampled narrow crossings at particular
        // chart locations. Retain those navigation samples when extending the
        // map, without overlaying two meshes in the renderer.
        const int first_inner = static_cast<int>(nodes_.size());
        const double inner_radius =
            recipe_.closed_ground ? std::min(recipe_.radius, .74 * space_.radius()) : recipe_.radius;
        inner_extent_ = space_.chart_extent(inner_radius);
        build_lattice(inner_extent_, false);
        join_inner_navigation(first_inner);
    } else {
        build_lattice(extent_, true);
        if (recipe_.crypt)
            clip_crypt_openings();
    }
    scenery_node_count_ = nodes_.size();
    if (recipe_.layout && (recipe_.layout->suspended_land || recipe_.layout->ground_rim))
        clip_ground_rim();
    if (!excavations_.empty())
        clip_foundation_openings();
    components_.assign(nodes_.size(), -1);
    int component_id = 0;
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i)
        if (nodes_[i].sample.walkable && !nodes_[i].edges.empty() && components_[i] < 0) {
            std::vector<int> pending{i};
            components_[i] = component_id;
            for (std::size_t j = 0; j < pending.size(); ++j)
                for (auto edge : nodes_[pending[j]].edges)
                    if (components_[edge.node] < 0) {
                        components_[edge.node] = component_id;
                        pending.push_back(edge.node);
                    }
            ++component_id;
        }
    join_structure_domains();
    for (std::size_t i = 0; i < home_count; ++i)
        homes_[i] = nearest(home_bases_[i]);
    for (std::size_t i = 1; i < home_count; ++i)
        if (components_[homes_[0]] != components_[homes_[i]])
            throw std::runtime_error("Map " + recipe_.id +
                                     " has disconnected fortress approaches at radius " +
                                     std::to_string(space_.radius()));
    build_sight_bounds();
}
std::optional<double> Terrain::edge_length(int a, int b) const {
    if (a < 0 || b < 0 || !nodes_[a].sample.walkable || !nodes_[b].sample.walkable ||
        !segment_legal(nodes_[a].base, nodes_[b].base))
        return {};
    return surface_length(nodes_[a].base, nodes_[b].base);
}
void Terrain::add_edge(int a, int b, double length) {
    nodes_[a].edges.push_back({b, length});
    nodes_[b].edges.push_back({a, length});
}
void Terrain::connect_nodes(int a, int b) {
    if (const auto length = edge_length(a, b))
        add_edge(a, b, *length);
}
void Terrain::build_lattice(double extent, bool render) {
    const auto *strip = recipe_.layout && recipe_.layout->strip ? &*recipe_.layout->strip : nullptr;
    const int cols = strip ? static_cast<int>(strip->east.size()) : grid_;
    const int rows = strip ? static_cast<int>(strip->north.size()) : grid_;
    cells_.assign(cols * rows, -1);
    for (int z = 0; z < rows; ++z) {
        const double center = strip ? strip->center(strip->north[z]) : 0.;
        for (int x = 0; x < cols; ++x) {
            h3::Vec b;
            if (strip)
                b = space_.from_fermi(center + strip->east[x], strip->north[z]);
            else {
                const double kx = extent * (2.0 * x / (grid_ - 1) - 1),
                             kz = extent * (2.0 * z / (grid_ - 1) - 1);
                if (kx * kx + kz * kz > extent * extent)
                    continue;
                b = space_.from_chart(kx, kz);
            }
            const auto s = sample(b);
            cells_[z * cols + x] = static_cast<int>(nodes_.size());
            nodes_.push_back({b, space_.lift(b, s.height), s, {}});
        }
    }
    if (render)
        for (int z = 0; z < rows - 1; ++z)
            for (int x = 0; x < cols - 1; ++x) {
                const int a = cells_[z * cols + x], b = cells_[z * cols + x + 1],
                          c = cells_[(z + 1) * cols + x], d = cells_[(z + 1) * cols + x + 1];
                if (a >= 0 && b >= 0 && c >= 0)
                    triangles_.push_back({{a, c, b}});
                if (b >= 0 && c >= 0 && d >= 0)
                    triangles_.push_back({{b, c, d}});
            }
    const int directions[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
    std::vector<std::array<int, 2>> edges;
    for (int z = 0; z < rows; ++z)
        for (int x = 0; x < cols; ++x) {
            const int a = cells_[z * cols + x];
            if (a < 0 || !nodes_[a].sample.walkable)
                continue;
            for (auto &dir : directions) {
                const int nx = x + dir[0], nz = z + dir[1];
                if (nx < 0 || nz < 0 || nx >= cols || nz >= rows)
                    continue;
                const int b = cells_[nz * cols + nx];
                if (b >= 0 && nodes_[b].sample.walkable)
                    edges.push_back({a, b});
            }
        }
    connect_edges(edges);
}
double Terrain::ground_area() const {
    if (recipe_.layout && recipe_.layout->strip) {
        const auto &strip = *recipe_.layout->strip;
        const double radius = space_.radius();
        double area = 0;
        for (std::size_t i = 1; i < strip.north.size(); ++i) {
            const double center = strip.center((strip.north[i] + strip.north[i - 1]) * .5);
            const double width = radius * (std::sinh((center + strip.east.back()) / radius) -
                                           std::sinh((center + strip.east.front()) / radius));
            area += width * (strip.north[i] - strip.north[i - 1]);
        }
        return area;
    }
    const double scaled = space_.radius() * space_.sine(playable_radius_ / (2 * space_.radius()));
    return 4 * std::numbers::pi * scaled * scaled;
}
double Terrain::home_angle(int faction) const {
    if (!recipe_.layout && recipe_.home_sites.empty() && feature_scale_ == 1)
        return faction_angle(faction, home_bases_.size());
    const auto base = keep_base(faction);
    return std::atan2(base.z, base.x);
}

h3::Vec Terrain::keep_position(int team) const {
    if (recipe_.layout || !recipe_.generate_scenery)
        return surface(keep_base(team));
    return space_.lift(keep_base(team), foundation_height(recipe_, space_));
}
h3::Vec Terrain::scenery_position(h3::Vec base) const {
    return feature_scale_ < 1 ? space_.lift(base, foundation_height(recipe_, space_)) : surface(base);
}
std::array<double, 2> Terrain::overview_coordinates(h3::Vec p) const {
    if (recipe_.layout && recipe_.layout->strip) {
        const auto [east, north, height] = space_.fermi(p);
        const auto &stations = recipe_.layout->strip->north;
        return {east / strip_atlas_extent_,
                (north - (stations.back() + stations.front()) * .5) / strip_atlas_extent_};
    }
    const auto b = space_.ground(p);
    const double length = std::hypot(b.x, b.z);
    if (recipe_.closed_ground && b.t < 0 && length < 1e-12)
        return {1, 0};
    const double radial = space_.spherical() ? std::atan2(length, b.t) : space_.inverse_sine(length);
    const double scale = length > 0 ? space_.radius() * radial / (playable_radius_ * length) : 0;
    return {b.x * scale, b.z * scale};
}
h3::Vec Terrain::overview_point(double x, double y) const {
    if (recipe_.layout && recipe_.layout->strip) {
        const auto &strip = *recipe_.layout->strip;
        const double center_north = (strip.north.back() + strip.north.front()) * .5;
        const double north =
            std::clamp(center_north + y * strip_atlas_extent_, strip.north.front(), strip.north.back());
        const double center = strip.center(north);
        return surface(space_.from_fermi(
            std::clamp(x * strip_atlas_extent_, center + strip.east.front(), center + strip.east.back()),
            north));
    }
    const double radial = std::min(.999999, std::hypot(x, y)) * playable_radius_;
    return surface(space_.point(radial, std::atan2(y, x)));
}
double Terrain::crossing_distance(double v) const {
    double distance = std::abs(v);
    for (double crossing : crossings_)
        distance = std::min(distance, std::abs(v - crossing));
    return distance;
}
std::array<double, 2> Terrain::excavation_coordinates(const Excavation &cut, h3::Vec base) const {
    auto tangent = h3::Vec{};
    if (space_.spherical()) {
        // Intersect the normal ray with the actual foundation plane. A
        // ground-frame rectangle expands past the stair opening at small L.
        const auto up = space_.up(cut.position);
        const double angle = std::atan2(-space_.dot(base, up), up.y);
        tangent = space_.log(cut.position, space_.lift(base, space_.radius() * angle));
    } else {
        tangent = space_.log(cut.base, base);
    }
    return {space_.dot(tangent, cut.frame.east), space_.dot(tangent, cut.frame.north)};
}
h3::Vec Terrain::excavation_ground(const Excavation &cut, const std::array<double, 2> &coordinates) const {
    const auto origin = space_.spherical() ? cut.position : cut.base;
    const auto tangent = cut.frame.east * coordinates[0] + cut.frame.north * coordinates[1];
    return space_.ground(space_.exp(origin, tangent));
}
const Terrain::Excavation *Terrain::excavation_at(h3::Vec base, double margin, bool opening) const {
    for (const auto &cut : excavations_) {
        if (opening && !cut.recipe.open_to_surface)
            continue;
        const double limit =
            margin >= -.005 ? cut.distance_limit : space_.distance_limit(cut.reach - 2 * margin);
        if (space_.distance_key(cut.base, base) > limit)
            continue;
        const auto [x, z] = excavation_coordinates(cut, base);
        const auto [x0, x1, z0, z1] = opening ? cut.recipe.opening : cut.recipe.bounds;
        if (x >= x0 + margin && x <= x1 - margin && z >= z0 + margin && z <= z1 - margin)
            return &cut;
    }
    return nullptr;
}
bool Terrain::foundation_opening(h3::Vec point, double tolerance) const {
    if (excavations_.empty())
        return false;
    const auto base = point.y == 0 ? point : space_.ground(point);
    return excavation_at(base, -tolerance, true) != nullptr;
}

bool Terrain::ceiling_covered(const Excavation &cut, h3::Vec base) const {
    const auto top = space_.lift(base, elevation(base));
    const double local_y = space_.dot(space_.log(cut.position, top), space_.up(cut.position));
    return local_y > *cut.recipe.ceiling + .03;
}

bool Terrain::terrain_overhead(h3::Vec point) const {
    if (excavations_.empty())
        return false;
    const auto base = space_.ground(point);
    const auto *cut = excavation_at(base, .01);
    return cut && cut->recipe.ceiling && !foundation_opening(base) &&
           space_.dot(space_.log(cut->position, point), space_.up(cut->position)) < *cut->recipe.ceiling &&
           ceiling_covered(*cut, base);
}
bool Terrain::enclosed(h3::Vec point) const {
    return terrain_overhead(point) || crypt_air(point, .01, true);
}
bool Terrain::ground_hole(h3::Vec point, double tolerance) const {
    return land_void(point) || foundation_opening(point, tolerance) || crypt_ground_hole(point, tolerance);
}
bool Terrain::land_void(h3::Vec point) const {
    if (!recipe_.layout)
        return false;
    const auto [east, north] = space_.fermi_ground(space_.ground(point));
    const auto &layout = *recipe_.layout;
    return (layout.ground_rim && layout.ground_rim(east, north) <= 0.) ||
           (layout.suspended_land && layout.suspended_land->rim(east, north) <= 0.);
}
bool Terrain::underground(h3::Vec point) const {
    if (!excavations_.empty())
        if (const auto *cut = excavation_at(space_.ground(point), .01)) {
            const double local_y = space_.dot(space_.log(cut->position, point), space_.up(cut->position));
            if (local_y >= cut->recipe.bottom && (!cut->recipe.ceiling || local_y <= *cut->recipe.ceiling) &&
                space_.height(point) < height(point) - .07)
                return true;
        }
    return crypt_air(point, .01, true);
}
bool Terrain::solid_at(h3::Vec point, double margin) const {
    const double normal = space_.height(point);
    if (space_.spherical() && std::abs(point.y) >= 1 - 1e-10)
        return normal < 0;
    const double top = height(point);
    if (normal >= top + margin)
        return false;
    if (recipe_.layout && recipe_.layout->suspended_land) {
        const auto [east, north] = space_.fermi_ground(space_.ground(point));
        const auto &land = *recipe_.layout->suspended_land;
        return land.rim(east, north) > 0 && normal >= top - land.thickness(east, north) - margin;
    }
    if (!excavations_.empty())
        if (const auto *cut = excavation_at(space_.ground(point), margin)) {
            const double local_y = space_.dot(space_.log(cut->position, point), space_.up(cut->position));
            return local_y < cut->recipe.bottom + margin ||
                   (cut->recipe.ceiling && local_y > *cut->recipe.ceiling - margin &&
                    !foundation_opening(point));
        }
    return !crypt_air(point, margin);
}
bool Terrain::body_clear(h3::Vec feet, double body_height) const {
    if (!valid_position(feet) || !within_boundary(feet))
        return false;
    constexpr double skin = 1e-5;
    const double bottom = space_.height(feet), grade = height(feet);
    if (bottom >= grade - skin)
        return true;
    if (const auto *cut = excavation_at(space_.ground(feet), -skin);
        cut && (!cut->recipe.ceiling || foundation_opening(feet)))
        return !solid_at(feet, -skin);
    if (solid_at(feet, -skin))
        return false;
    // The open span below grade is a cave, crypt or excavation. Test the
    // column even when the head is already above a thin layer of cover.
    const auto head = space_.lift(space_.ground(feet), std::min(bottom + body_height, grade - 2 * skin));
    return !solid_at(head, -skin);
}
double Terrain::elevation(h3::Vec b, ElevationInfo *info, bool include_building_sites) const {
    if (recipe_.layout) {
        const auto [east, north] = space_.fermi_ground(space_.spherical() ? space_.ground(b) : b);
        const double height = recipe_.layout->height(east, north);
        if (info)
            *info = {east, north, 0, flooded(b, height), false, true};
        return height;
    }
    const double L = space_.radius();
    const auto projected = space_.chart_ground(b);
    const bool spherical = space_.spherical();
    struct Blend {
        double height, factor;
    };
    std::array<Blend, 7 * max_factions + 1 + max_building_sites> pad_blends;
    std::size_t pad_count = 0;
    // A final inner-pad override previously erased all hill/river and overlapping
    // pad work. Resolve that exact predicate first, collecting every other blend
    // once in the same home-then-site order as the canonical recipe.
    for (const auto &pad : pads_) {
        if (!include_building_sites && pad.building_site)
            continue;
        const double dx = projected[0] - pad.chart[0], dz = projected[1] - pad.chart[1];
        const double dt = spherical ? b.t - pad.base.t : 0.;
        if (dx * dx + dz * dz + dt * dt > pad.chord_squared)
            continue;
        const double distance = space_.dist(b, pad.base);
        if (distance >= pad.edge)
            continue;
        double height = pad.height;
        if (pad.foundation_tangent > 0) {
            // Match the keep's native tangent foundation plane. The ground
            // remains a small distance below it and meets it at a low step.
            height -= foundation_clearance;
            if (!space_.flat()) {
                const double cosine = space_.dot(b, pad.base) * (spherical ? 1 : -1);
                const double tangent = pad.foundation_tangent * cosine;
                height = L * (spherical ? std::atan(tangent) : std::atanh(std::min(.95, tangent))) -
                         foundation_clearance;
            }
        }
        if (distance <= pad.flat && feature_scale_ == 1) {
            if (info)
                *info = {};
            return crypt_cover(b, height);
        }
        const double t = std::max(0., (distance - pad.flat) / (pad.edge - pad.flat));
        pad_blends[pad_count++] = {height, t * t * (3 - 2 * t)};
    }
    auto apply_pads = [&](double height) {
        if (feature_scale_ < 1) {
            // Overlapping pads have competing foundation planes. Raise the
            // ground smoothly where a pad needs fill, then trim it against
            // all the adjoining planes so it stays below their floors.
            double raised = height;
            for (std::size_t i = 0; i < pad_count; ++i)
                raised = std::max(raised, std::lerp(pad_blends[i].height, height, pad_blends[i].factor));
            double trimmed = raised;
            for (std::size_t i = 0; i < pad_count; ++i)
                trimmed = std::min(trimmed, std::lerp(pad_blends[i].height, raised, pad_blends[i].factor));
            return trimmed;
        }
        for (std::size_t i = 0; i < pad_count; ++i)
            height = std::lerp(pad_blends[i].height, height, pad_blends[i].factor);
        return height;
    };
    const bool floodplain = recipe_.rivers && recipe_.water_level.has_value();
    const double level = water_level();
    const double flood = flood_line();
    const auto dry_land = [&](double height) {
        if (!floodplain)
            return height;
        return raised_terrace(height, level);
    };
    auto globe_height = [&]() {
        return dry_land(3.3 + recipe_.relief * (.34 * std::sin(7 * b.t + 4 * b.x + phase_) *
                                                    std::cos(6 * b.z - 3 * b.t - phase_) +
                                                .22 * std::sin(11 * b.x - 3 * b.z + phase_)));
    };
    if (recipe_.closed_ground && b.t <= .28) {
        const double height = crypt_cover(b, apply_pads(crypt_grade(b, globe_height())));
        if (info)
            *info = {.wet = height < flood};
        return height;
    }
    // Fermi coordinates of the reference ground slice parameterize the recipe.
    const double u = L * space_.inverse_sine(spherical ? std::clamp(b.x, -1., 1.) : b.x);
    const double v = L * (space_.flat() ? b.z
                          : spherical   ? std::atan2(b.z, b.t)
                                        : std::atanh(std::clamp(b.z / b.t, -.999999, .999999)));
    const Hills hill = hills(recipe_.rolling_hills);
    const double east = u / feature_scale_, north = v / feature_scale_;
    double h = dry_land(hill_height(hill, recipe_.relief * feature_scale_, phase_, east, north) +
                        feature_scale_ * ridge_height(hill, east - 13, north - 16));
    const double land_height = h;
    double bank = 1000;
    for (int i = 0; i < recipe_.rivers; ++i)
        bank = std::min(bank,
                        std::abs(east - (i - (recipe_.rivers - 1) * .5) * river_spacing() / feature_scale_));
    bool wet = bank < 2.7;
    const double crossing = crossing_distance(v);
    bool bridge = wet && crossing < 3.3;
    if (floodplain && bank < 19.5) {
        // A shallow channel cuts into a low floodplain. The terrace rejoins
        // the original hills over a much longer grade than the shore itself.
        const double plain = std::lerp(level + .48, land_height, eased((bank - 7.5) / 12));
        h = std::lerp(level - .54 * feature_scale_, plain, eased((bank - 1.95) / 4.6));
        const double shoulder = crossing * space_.cosine(u / L);
        bridge = wet && shoulder < 3.3;
        if (bank < 9.4 && shoulder < 6.05) {
            const double ramp = std::lerp(level + .36, plain, eased((bank - 3.05) / 6.35));
            h = std::lerp(h, ramp, 1 - eased((shoulder - 3.3) / 2.75));
        }
    } else if (!floodplain && bank < 5.2) {
        const double f = std::clamp((bank - 2.7) / 2.5, 0.0, 1.0);
        h = std::lerp(-1.15, h, f * f * (3 - 2 * f));
    }
    // Keep the complete authored bridge deck flat. Outside its lateral edge,
    // smoothly rejoin the original channel/bank instead of switching height at
    // crossing=3.3. That switch created a thin cliff which coarse graph samples
    // could miss while actual movement encountered it halfway along an edge.
    if (!floodplain && bank < 7.5 && crossing < 5.8) {
        const double ramp = std::clamp((bank - 3.0) / 4.5, 0.0, 1.0);
        const double lateral = std::clamp((crossing - 3.3) / 2.5, 0.0, 1.0);
        const double blend = 1 - lateral * lateral * (3 - 2 * lateral);
        const double approach = std::lerp(2.45, land_height, ramp * ramp * (3 - 2 * ramp));
        h = std::lerp(h, approach, blend);
    }
    if (recipe_.crypt && !spherical && east > -30 && east < 60 && std::abs(north) < 44) {
        // Blend a calm barrow clearing into the rolling ground. The surface
        // stays intact over the separate underground floor.
        const auto smooth = [](double t) {
            t = std::clamp(t, 0.0, 1.0);
            return t * t * (3 - 2 * t);
        };
        // Fade the clearing gradually into surrounding hills. A short blend
        // could otherwise turn the adjacent broad ridge into an abrupt wall.
        const double district =
            (1 - smooth((std::abs(east) - 9) / 21)) * (1 - smooth((std::abs(north) - 23) / 21));
        const double network = smooth((east + 6) / 12) * (1 - smooth((east - 44) / 16)) *
                               (1 - smooth((std::abs(north) - 7) / 12));
        h = std::lerp(h, site_height, std::max(district, network));
    }
    if (recipe_.closed_ground && b.t < .78) {
        // Fade the local river/crypt recipe into a globally continuous height
        // field before the longitude seam. Ground directions are native S2 points.
        const double blend = (.78 - b.t) / .50;
        h = std::lerp(h, globe_height(), blend * blend * (3 - 2 * blend));
    }
    h = crypt_cover(b, apply_pads(crypt_grade(b, h)));
    // Flooding follows the final surface, including graded pad/bridge edges.
    // A raised river blend is dry land. An untouched channel is submerged.
    if (h >= flood) {
        if (!bridge)
            wet = false;
    } else {
        wet = true;
        bridge = false;
    }
    if (info)
        *info = {u, v, crossing, wet, bridge, true};
    return h;
}
double Terrain::water_level_at(h3::Vec point) const {
    if (recipe_.layout && recipe_.layout->water_elevation) {
        const auto [east, north] = space_.fermi_ground(space_.ground(point));
        return recipe_.layout->water_elevation(east, north);
    }
    return water_level();
}

bool Terrain::flooded(h3::Vec ground, double height) const {
    const auto &layout = recipe_.layout;
    if (!layout || (!layout->water_region && !layout->water_elevation))
        return height < flood_line();
    if (!layout->water_elevation && height >= flood_line())
        return false;
    const auto [east, north] = space_.fermi_ground(ground);
    const double cutoff = layout->water_elevation ? layout->water_elevation(east, north) : flood_line();
    return height < cutoff && (!layout->water_region || layout->water_region(east, north) > 0);
}
bool Terrain::within_boundary(h3::Vec point) const {
    if (!recipe_.layout || !recipe_.layout->inside_boundary)
        return true;
    const auto [east, north] = space_.fermi_ground(space_.ground(point));
    return recipe_.layout->inside_boundary(east, north);
}
bool Terrain::ground_contact(h3::Vec b, double h, double radial, bool include_building_sites) const {
    if ((!recipe_.closed_ground && radial >= playable_radius_ - .8) || !within_boundary(b) ||
        (include_building_sites ? ground_hole(b) : land_void(b) || crypt_ground_hole(b)))
        return false;
    const bool wet = flooded(b, h);
    bool supported_water = false;
    if (wet && recipe_.layout && recipe_.layout->shallow_depth) {
        const auto coordinates = space_.fermi(b);
        const double depth = recipe_.layout->shallow_depth(coordinates[0], coordinates[1]);
        supported_water = depth > 0 && h >= water_level_at(b) - depth;
    }
    if (wet && !supported_water)
        return false;
    if (recipe_.layout && recipe_.layout->strip) {
        const auto &strip = *recipe_.layout->strip;
        const auto [east, north, height] = space_.fermi(b);
        const double side = east - strip.center(north);
        return north >= strip.north.front() + .8 && north <= strip.north.back() - .8 &&
               side >= strip.east.front() + .8 && side <= strip.east.back() - .8;
    }
    return true;
}
bool Terrain::ground_contact(h3::Vec point) const {
    const auto base = space_.ground(point);
    return ground_contact(base, elevation(base), space_.dist(h3::origin(), base), true);
}
std::array<double, 2> Terrain::grade(h3::Vec base, double height, bool include_building_sites) const {
    const auto frame = space_.frame(base);
    constexpr double spacing = .15;
    const auto slope = [&](h3::Vec axis) {
        const auto sample = [&](double offset) {
            return elevation(space_.ground(space_.exp(base, axis * offset)), nullptr, include_building_sites);
        };
        return (sample(spacing) - sample(-spacing)) / (2 * spacing * space_.cosine(height / space_.radius()));
    };
    return {slope(frame.east), slope(frame.north)};
}
bool Terrain::walkable(h3::Vec b, double h, double radial, bool include_building_sites) const {
    if (!ground_contact(b, h, radial, include_building_sites))
        return false;
    const auto [east, north] = grade(b, h, include_building_sites);
    return std::hypot(east, north) < .95;
}
h3::Vec Terrain::surface_normal(h3::Vec point) const {
    const auto frame = space_.frame(point);
    const auto [east, north] = grade(space_.ground(point), space_.height(point), true);
    return space_.unit(frame.up - frame.east * east - frame.north * north);
}
bool Terrain::downhill_support(h3::Vec from, h3::Vec to) const {
    const auto a = space_.ground(from), b = space_.ground(to);
    const double last = space_.height(from), next = elevation(b);
    const double drop = last - next;
    const double run = space_.dist(a, b) * space_.cosine((last + next) / (2 * space_.radius()));
    return drop >= -1e-7 && drop <= 2.0 * run + 1e-7 &&
           ground_contact(b, next, space_.dist(h3::origin(), b), true);
}
SurfaceSample Terrain::sample(h3::Vec p) const {
    return sample_ground(space_.ground(p), true);
}
SurfaceSample Terrain::scenery_sample(h3::Vec p) const {
    return sample_ground(space_.ground(p), false);
}
SurfaceSample Terrain::sample_ground(h3::Vec b, bool include_building_sites) const {
    const double L = space_.radius();
    ElevationInfo info;
    const double h = elevation(b, &info, include_building_sites);
    const bool local_river = recipe_.rivers && (!recipe_.closed_ground || b.t > .28);
    if (!info.coordinates_ready && (!recipe_.closed_ground || local_river)) {
        info.u = L * space_.inverse_sine(space_.spherical() ? std::clamp(b.x, -1., 1.) : b.x);
        info.v = L * (space_.flat()        ? b.z
                      : space_.spherical() ? std::atan2(b.z, b.t)
                                           : std::atanh(std::clamp(b.z / b.t, -.999999, .999999)));
        info.crossing = crossing_distance(info.v);
    }
    const double radial = space_.dist(h3::origin(), b);
    const bool walk = walkable(b, h, radial, include_building_sites);
    const double road_width = space_.sine(1.4 * feature_scale_ / L) * std::sqrt(2.0);
    const bool road = recipe_.layout ? recipe_.layout->trail(info.u, info.v) > .5
                                     : std::abs(b.x - b.z) < road_width || std::abs(b.x + b.z) < road_width ||
                                           (local_river && info.crossing < 2.4 * feature_scale_);
    auto color = recipe_.grass;
    const double grain =
        recipe_.closed_ground ? L * (.63 * b.x + .39 * b.z + .21 * b.t) : info.u * .7 + info.v * .3;
    const double height_shade = recipe_.layout && recipe_.layout->strip ? std::min(.25, h * .008) : h * .008;
    const float shade = static_cast<float>(.92 + .09 * std::sin(grain) + height_shade);
    for (auto &c : color)
        c *= shade;
    if (road && !info.wet)
        color = recipe_.road_color;
    if (info.wet)
        color = info.bridge ? std::array<float, 3>{.57f, .53f, .43f} : recipe_.water;
    if (!walk && !info.wet && (recipe_.closed_ground || radial < playable_radius_ - .8)) {
        if (recipe_.layout && recipe_.layout->suspended_land) {
            color = {.25f * shade, .20f * shade, .33f * shade};
        } else if (recipe_.layout && recipe_.layout->strip) {
            const float frost = .025f * static_cast<float>(std::sin(grain * .24));
            color = {.44f + frost, .52f + frost, .60f + frost};
        } else {
            color = recipe_.layout ? std::array<float, 3>{.30f, .37f, .45f}
                                   : std::array<float, 3>{.49f, .49f, .43f};
        }
    }
    if (recipe_.layout && recipe_.layout->dry_transition && recipe_.layout->ground_cover && !info.wet) {
        const float dry = static_cast<float>(recipe_.layout->ground_cover(info.u, info.v, 0.)[1]);
        const auto ochre = road   ? std::array{.64f, .47f, .29f}
                           : walk ? std::array{.48f, .35f, .19f}
                                  : std::array{.67f, .48f, .29f};
        for (std::size_t k = 0; k < color.size(); ++k)
            color[k] = std::lerp(color[k], ochre[k] * shade, dry);
    }
    if (recipe_.layout && recipe_.layout->surface_color)
        color = recipe_.layout->surface_color(info.u, info.v, h, info.wet, road, color);
    return {h, walk, flooded(b, h), info.bridge, road, color};
}
double Terrain::trail(h3::Vec point) const {
    if (!recipe_.layout)
        return 0;
    const auto coordinates = space_.fermi(point);
    return recipe_.layout->trail(coordinates[0], coordinates[1]);
}
double Terrain::height(h3::Vec p) const {
    return elevation(space_.ground(p));
}
h3::Vec Terrain::surface(h3::Vec p) const {
    const auto b = space_.ground(p);
    return space_.lift(b, elevation(b));
}
h3::Vec Terrain::surface(h3::Vec p, bool &is_walkable) const {
    const auto base = space_.ground(p);
    const double height = elevation(base);
    is_walkable = walkable(base, height, space_.dist(h3::origin(), base));
    return space_.lift(base, height);
}
bool Terrain::legal(h3::Vec p) const {
    const auto b = space_.ground(p);
    return walkable(b, elevation(b), space_.dist(h3::origin(), b));
}
bool Terrain::segment_legal(h3::Vec a, h3::Vec b) const {
    a = space_.ground(a);
    b = space_.ground(b);
    const double distance = space_.dist(a, b);
    if (space_.spherical() && distance >= (std::numbers::pi - 1e-6) * space_.radius())
        return false;
    const int count = std::max(1, static_cast<int>(std::ceil(distance / .35)));
    const auto direction = space_.log(a, b);
    for (int i = 0; i <= count; ++i)
        if (!legal(space_.exp(a, direction * (static_cast<double>(i) / count))))
            return false;
    return true;
}
double Terrain::surface_length(h3::Vec a, h3::Vec b, int panels) const {
    a = space_.ground(a);
    b = space_.ground(b);
    return surface_length(a, b, panels, surface(a));
}
double Terrain::surface_length(h3::Vec a, h3::Vec b, int panels, h3::Vec lifted_start) const {
    const double d = space_.dist(a, b);
    if (d < 1e-10)
        return 0;
    panels = std::clamp(std::max(panels, static_cast<int>(std::ceil(d / .5))), 2, 512);
    // Sum short ambient chords along the lifted curve: convergent quadrature of
    // the actual recipe surface, including its height derivative and warp.
    auto previous = lifted_start;
    const auto direction = space_.log(a, b);
    double sum = 0;
    for (int i = 1; i <= panels; ++i) {
        const auto p = surface(space_.exp(a, direction * (static_cast<double>(i) / panels)));
        sum += space_.dist(previous, p);
        previous = p;
    }
    return std::max(sum, space_.dist(lifted_start, surface(b)));
}
SurfaceMove Terrain::advance(h3::Vec p, h3::Vec goal, double metres, bool allow_steep_descent) const {
    if (!std::isfinite(metres) || metres < 0 || metres > 4)
        throw std::invalid_argument("Invalid surface movement budget");
    if (metres == 0)
        return {p, 0};
    const auto a = space_.ground(p), b = space_.ground(goal);
    const double d = space_.dist(a, b);
    if (d < 1e-8)
        return {surface(p), 0};
    if (space_.spherical() && d >= (std::numbers::pi - 1e-6) * space_.radius())
        return {p, 0};
    const auto direction = space_.log(a, b);
    const auto lifted_start = surface(space_.ground(a));
    const auto length = [&](double fraction) {
        return surface_length(space_.ground(a), space_.ground(space_.exp(a, direction * fraction)), 4,
                              lifted_start);
    };
    double low = 0, high = std::min(1.0, metres / d), low_length = 0;
    double high_length = length(high);
    if (high_length <= metres) {
        low = high;
        low_length = high_length;
    } else {
        // The ground chord supplies a conservative upper bound. A short,
        // smooth terrain step normally needs only one or two length probes;
        // every accepted lower bound still uses the native lifted curve.
        const double tolerance = std::max(1e-8, metres * 1e-6);
        for (int iteration = 0; iteration < 4; ++iteration) {
            const double fraction = (metres - low_length) / std::max(1e-12, high_length - low_length);
            const double candidate = std::lerp(low, high, std::clamp(fraction * (1 - 1e-8), .001, .999));
            const double candidate_length = length(candidate);
            if (candidate_length <= metres) {
                low = candidate;
                low_length = candidate_length;
                if (metres - low_length <= tolerance)
                    break;
            } else {
                high = candidate;
                high_length = candidate_length;
            }
        }
        if (metres - low_length > tolerance)
            for (int iteration = 0; iteration < 12; ++iteration) {
                const double candidate = (low + high) * .5;
                const double candidate_length = length(candidate);
                if (candidate_length > metres)
                    high = candidate;
                else {
                    low = candidate;
                    low_length = candidate_length;
                }
            }
    }
    const auto base = space_.exp(a, direction * low);
    if (segment_legal(a, base))
        return {surface(base), low_length, true, false};
    if (!allow_steep_descent || !ground_contact(p))
        return {p, 0};
    // Follow the supported prefix in the same physical movement budget.
    const int count = std::max(1, static_cast<int>(std::ceil(low_length / .10)));
    auto at = p;
    int accepted = 0;
    for (int i = 1; i <= count; ++i) {
        const auto next = surface(space_.interpolate(a, base, static_cast<double>(i) / count));
        if (!downhill_support(at, next) && !segment_legal(at, next))
            break;
        at = next;
        accepted = i;
    }
    const double accepted_length = accepted == count ? low_length
                                   : accepted        ? surface_length(a, space_.ground(at), 4)
                                                     : 0;
    return {at, accepted_length, true, false};
}
void Terrain::build_sight_bounds() {
    if (!space_.hyperbolic() || recipe_.layout || !std::isfinite(recipe_.relief))
        return;
    const double L = space_.radius();
    // The GPU only admits endpoints inside this coordinate range. Hyperbolic
    // interpolation keeps B.x and the Klein north coordinate within it.
    const double extent = std::min(1.75 * L, playable_radius_ + 32.);
    auto &grid = sight_bounds_;
    grid.side = 256;
    grid.x_min = static_cast<float>(-std::sinh(extent / L));
    grid.z_min = static_cast<float>(-std::tanh(extent / L));
    grid.x_step = -2 * grid.x_min / grid.side;
    grid.z_step = -2 * grid.z_min / grid.side;
    grid.heights.reserve(grid.side * grid.side);
    const auto hill = hills(recipe_.rolling_hills);
    const double wave_east =
        std::abs(recipe_.relief) * (hill.wave * hill.east + hill.diagonal_wave * hill.diagonal);
    const double wave_north =
        std::abs(recipe_.relief) * (hill.wave * hill.north + hill.diagonal_wave * hill.diagonal);
    const bool floodplain = recipe_.rivers && recipe_.water_level.has_value();
    for (unsigned row = 0; row < grid.side; ++row) {
        // Covers float sinh stepping, projection and rounding at a cell edge.
        constexpr double guard = 3e-4;
        const double z = grid.z_min + static_cast<double>(row) * grid.z_step;
        const double v0 = L * std::atanh(z - guard), v1 = L * std::atanh(z + grid.z_step + guard);
        for (unsigned column = 0; column < grid.side; ++column) {
            const double x = grid.x_min + static_cast<double>(column) * grid.x_step;
            const double u0 = L * std::asinh(x - guard), u1 = L * std::asinh(x + grid.x_step + guard);
            const double u = .5 * (u0 + u1), v = .5 * (v0 + v1);
            const double du = .5 * (u1 - u0), dv = .5 * (v1 - v0);
            const double wave = hill_height(hill, recipe_.relief, phase_, u, v);
            const double variation = du * wave_east + dv * wave_north;
            double upper =
                wave + variation +
                ridge_height(hill, std::max(0., std::abs(u - 13) - du), std::max(0., std::abs(v - 16) - dv));
            double lower =
                wave - variation + ridge_height(hill, std::abs(u - 13) + du, std::abs(v - 16) + dv);
            if (floodplain) {
                upper = raised_terrace(upper, water_level());
                lower = raised_terrace(lower, water_level());
            }
            // Enclose the channels, bridge grades and crypt clearing only
            // where their blends can affect the base height field.
            for (int river = 0; river < recipe_.rivers; ++river) {
                const double bank =
                    std::max(0., std::abs(u - (river - (recipe_.rivers - 1) * .5) * 20.) - du);
                if (floodplain && bank < 19.5) {
                    lower = std::min(lower, water_level() - .54);
                    upper = std::max(upper, water_level() + .48);
                }
                if (!floodplain && bank < 5.2)
                    lower = std::min(lower, -1.15);
                if (!floodplain && bank < 7.5 && crossing_distance(v) < 5.8 + dv) {
                    lower = std::min(lower, 2.45);
                    upper = std::max(upper, 2.45);
                }
            }
            if (recipe_.crypt && u1 > -30 && u0 < 60 && v0 < 44 && v1 > -44) {
                lower = std::min(lower, site_height);
                upper = std::max(upper, site_height);
            }
            const auto base = space_.from_fermi(u, v);
            // Fermi ds² = du² + cosh²(u/L) dv². Travel north at the
            // centre's u, then east to bound the distance to any cell point.
            const double reach = du + std::cosh(u / L) * dv + .01;
            for (const auto &pad : pads_) {
                const double distance = space_.dist(base, pad.base);
                if (distance > pad.edge + reach)
                    continue;
                double pad_low = pad.height, pad_high = pad.height;
                if (pad.foundation_tangent > 0) {
                    const auto height = [&](double d) {
                        return L * std::atanh(std::min(.95, pad.foundation_tangent * std::cosh(d / L))) -
                               foundation_clearance;
                    };
                    pad_low = height(std::max(0., distance - reach));
                    pad_high = height(std::min(pad.edge, distance + reach));
                }
                if (distance + reach < pad.flat) {
                    lower = pad_low;
                    upper = pad_high;
                    break;
                }
                lower = std::min(lower, pad_low);
                upper = std::max(upper, pad_high);
            }
            for (const auto &room : crypt_passages_)
                if (room.room == CryptRoom::Ramp &&
                    space_.dist(base, crypt_ramp_base(room, {0, room.rim_station})) <= reach + 6)
                    upper = std::max(upper, room.rim_height);
            const bool carved =
                recipe_.crypt || std::any_of(excavations_.begin(), excavations_.end(), [&](const auto &cut) {
                    return space_.dist(base, cut.base) <= cut.reach + reach;
                });
            const auto to_y = [&](double height) { return static_cast<float>(std::sinh(height / L)); };
            grid.heights.push_back(
                {carved ? -std::numeric_limits<float>::infinity() : to_y(lower + sight_terrain_margin - .04),
                 to_y(upper + sight_terrain_margin + .04)});
        }
    }
    auto side = grid.side;
    for (const auto *child = &grid.heights; side > 1; child = &grid.mip.back()) {
        const auto parent_side = side / 2;
        std::vector<std::array<float, 2>> parent;
        parent.reserve(parent_side * parent_side);
        for (unsigned z = 0; z < side; z += 2)
            for (unsigned x = 0; x < side; x += 2) {
                const auto i = z * side + x;
                parent.push_back({std::min({(*child)[i][0], (*child)[i + 1][0], (*child)[i + side][0],
                                            (*child)[i + side + 1][0]}),
                                  std::max({(*child)[i][1], (*child)[i + 1][1], (*child)[i + side][1],
                                            (*child)[i + side + 1][1]})});
            }
        grid.mip.push_back(std::move(parent));
        side = parent_side;
    }
}

SightCoverage Terrain::sight_coverage(const SightVolume &from, const SightVolume &to) const {
    const auto &grid = sight_bounds_;
    if (!grid.side)
        return SightCoverage::Unknown;
    const auto bounds = [&](const SightVolume &volume) {
        const auto closest = [](double low, double high) { return std::max({0., low, -high}); };
        const auto farthest = [](double low, double high) { return std::max(std::abs(low), std::abs(high)); };
        const double near_x = closest(volume.low[0], volume.high[0]);
        const double near_y = closest(volume.low[1], volume.high[1]);
        const double near_z = closest(volume.low[2], volume.high[2]);
        const double far_x = farthest(volume.low[0], volume.high[0]);
        const double far_y = farthest(volume.low[1], volume.high[1]);
        const double far_z = farthest(volume.low[2], volume.high[2]);
        const double near_base = 1 - near_x * near_x - near_z * near_z;
        const double far_base = 1 - far_x * far_x - far_z * far_z;
        constexpr auto unknown =
            std::array{-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
        if (far_base - far_y * far_y <= 0)
            return unknown;
        const double small = std::sqrt(near_base), large = std::sqrt(far_base);
        // On the hyperboloid, B.x = kx / sqrt(1 - kx² - kz²) and
        // P.y = ky / sqrt(1 - kx² - ky² - kz²). Bound the chart box before
        // consulting the conservative native terrain envelope.
        const double x0 = (volume.low[0] / (volume.low[0] < 0 ? large : small) - grid.x_min) / grid.x_step;
        const double x1 = (volume.high[0] / (volume.high[0] > 0 ? large : small) - grid.x_min) / grid.x_step;
        const double z0 = (volume.low[2] - grid.z_min) / grid.z_step;
        const double z1 = (volume.high[2] - grid.z_min) / grid.z_step;
        if (x0 < 0 || x1 >= grid.side || z0 < 0 || z1 >= grid.side)
            return unknown;
        const auto x = static_cast<unsigned>(x0), end_x = static_cast<unsigned>(x1);
        const auto z = static_cast<unsigned>(z0), end_z = static_cast<unsigned>(z1);
        const unsigned level = std::bit_width(std::max(end_x - x, end_z - z));
        const auto &heights = level == 0 ? grid.heights : grid.mip[level - 1];
        const auto stride = grid.side >> level;
        float low = std::numeric_limits<float>::infinity(), high = -low;
        for (unsigned row = z >> level; row <= (end_z >> level); ++row)
            for (unsigned col = x >> level; col <= (end_x >> level); ++col) {
                const auto &range = heights[row * stride + col];
                low = std::min(low, range[0]);
                high = std::max(high, range[1]);
            }
        const double min_y = volume.low[1] / std::sqrt(volume.low[1] < 0 ? far_base - far_y * far_y
                                                                         : near_base - near_y * near_y);
        const double max_y = volume.high[1] / std::sqrt(volume.high[1] > 0 ? far_base - far_y * far_y
                                                                           : near_base - near_y * near_y);
        return std::array{low - max_y, high - min_y};
    };
    const auto hull = [&](double start, double end) {
        SightVolume swept;
        for (unsigned i = 0; i < 3; ++i) {
            swept.low[i] =
                std::min(std::lerp(from.low[i], to.low[i], start), std::lerp(from.low[i], to.low[i], end));
            swept.high[i] = std::max(std::lerp(from.high[i], to.high[i], start),
                                     std::lerp(from.high[i], to.high[i], end));
        }
        return swept;
    };
    const auto interpolate = [](std::array<double, 3> a, std::array<double, 3> b) {
        return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
    };
    const double span = std::max(interpolate(from.low, to.high), interpolate(to.low, from.high));
    const int parts = std::clamp(static_cast<int>(std::ceil(span / .018)), 4, 48);
    const double sample_span = sight_sample_span(from, to);
    bool clear = true;
    int solid_run = 0;
    // Projecting the geodesic into Klein can only shorten sample gaps to at
    // most spacing / L. A fully solid run wider than that on any axis must
    // contain an interior sample of even the worst endpoint pair.
    for (int i = 0; i < parts; ++i) {
        const auto [low, high] =
            bounds(hull(static_cast<double>(i) / parts, static_cast<double>(i + 1) / parts));
        clear &= high < -1e-6;
        solid_run = low > 1e-6 ? solid_run + 1 : 0;
        if (sample_span * solid_run / parts > sight_terrain_spacing / space_.radius() + 1e-8)
            return SightCoverage::Blocked;
    }
    return clear ? SightCoverage::Clear : SightCoverage::Unknown;
}

bool Terrain::line_of_sight(h3::Vec a, h3::Vec b) const {
    const double distance = space_.dist(a, b);
    if (space_.spherical() && distance >= (std::numbers::pi - 1e-6) * space_.radius())
        return false;
    const int n = std::max(2, static_cast<int>(std::ceil(distance / sight_terrain_spacing)));
    const auto direction = space_.log(a, b);
    const auto blocked = [&](int i) {
        const auto point = space_.exp(a, direction * (static_cast<double>(i) / n));
        return !above_sight_ceiling(point) && solid_at(point, sight_terrain_margin);
    };
    // A distant ridge often blocks the ray. Try a sparse subset of its
    // original indices first on expensive immutable fields. A clear ray
    // must still pass every original sample, including a one-sample lip.
    if (n >= 16 && recipe_.layout && recipe_.layout->parallel_terrain_sight) {
        for (int i=3; i<n; i+=6)
            if (blocked(i)) return false;
        for (int i=1; i<n; ++i)
            if (i%6!=3 && blocked(i)) return false;
    } else {
        for (int i=1; i<n; ++i)
            if (blocked(i)) return false;
    }
    return true;
}
bool Terrain::above_sight_ceiling(h3::Vec p) const {
    const auto &grid = sight_bounds_;
    if (!grid.side)
        return false;
    const double x = (p.x / std::sqrt(1 + p.y * p.y) - grid.x_min) / grid.x_step;
    const double z = (p.z / p.t - grid.z_min) / grid.z_step;
    return x >= 0 && z >= 0 && x < grid.side && z < grid.side &&
           p.y > grid.heights[static_cast<unsigned>(z) * grid.side + static_cast<unsigned>(x)][1];
}
int Terrain::nearest(h3::Vec p, int component_id) const {
    if (!rings_.empty())
        return nearest_ring(p, component_id);
    const auto *strip = recipe_.layout && recipe_.layout->strip ? &*recipe_.layout->strip : nullptr;
    const int cols = strip ? static_cast<int>(strip->east.size()) : grid_;
    const int rows = strip ? static_cast<int>(strip->north.size()) : grid_;
    int x, z;
    if (strip) {
        const auto closest_knot = [](const std::vector<double> &axis, double value) {
            auto knot = std::lower_bound(axis.begin(), axis.end(), value);
            if (knot == axis.end() || (knot != axis.begin() && *knot - value > value - *(knot - 1)))
                --knot;
            return static_cast<int>(knot - axis.begin());
        };
        const auto [east, north, height] = space_.fermi(p);
        z = closest_knot(strip->north, north);
        x = closest_knot(strip->east, east - strip->center(strip->north[z]));
    } else {
        const auto k = space_.chart(p);
        x = static_cast<int>(std::round((k[0] / extent_ + 1) * .5 * (grid_ - 1)));
        z = static_cast<int>(std::round((k[1] / extent_ + 1) * .5 * (grid_ - 1)));
    }
    int best = -1;
    double score = std::numeric_limits<double>::infinity();
    // Local chart lookup is an explicit snapping policy, not an intrinsic exact-nearest promise.
    for (int r = 0; r <= 6 && best < 0; ++r)
        for (int dz = -r; dz <= r; ++dz)
            for (int dx = -r; dx <= r; ++dx) {
                const int nx = x + dx, nz = z + dz;
                if (nx < 0 || nz < 0 || nx >= cols || nz >= rows)
                    continue;
                const int id = cells_[nz * cols + nx];
                if (id < 0 || !nodes_[id].sample.walkable || nodes_[id].edges.empty() ||
                    (component_id >= 0 && components_[id] != component_id))
                    continue;
                const double d = space_.dist(p, nodes_[id].point);
                if (d < score) {
                    score = d;
                    best = id;
                }
            }
    if (best < 0)
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i)
            if (nodes_[i].sample.walkable && !nodes_[i].edges.empty() &&
                (component_id < 0 || components_[i] == component_id)) {
                const double d = space_.dist(p, nodes_[i].point);
                if (d < score) {
                    score = d;
                    best = i;
                }
            }
    if (best < 0)
        throw std::runtime_error("No traversable terrain node");
    return best;
}
std::vector<int> Terrain::path(int from, int to) const {
    if (from < 0 || to < 0 || from >= static_cast<int>(nodes_.size()) ||
        to >= static_cast<int>(nodes_.size()))
        return {};
    if (!nodes_[from].sample.walkable || !nodes_[to].sample.walkable)
        return {};
    std::vector<double> g(nodes_.size(), std::numeric_limits<double>::infinity());
    std::vector<int> parent(nodes_.size(), -1);
    std::vector<bool> closed(nodes_.size());
    using Entry = std::pair<double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    g[from] = 0;
    open.push({space_.dist(nodes_[from].point, nodes_[to].point), from});
    while (!open.empty()) {
        const int a = open.top().second;
        open.pop();
        if (closed[a])
            continue;
        if (a == to) {
            std::vector<int> route;
            for (int j = to; j != -1; j = parent[j])
                route.push_back(j);
            std::reverse(route.begin(), route.end());
            return route;
        }
        closed[a] = true;
        for (auto edge : nodes_[a].edges)
            if (!closed[edge.node] && g[a] + edge.length < g[edge.node]) {
                g[edge.node] = g[a] + edge.length;
                parent[edge.node] = a;
                open.push({g[edge.node] + space_.dist(nodes_[edge.node].point, nodes_[to].point), edge.node});
            }
    }
    return {};
}
double Terrain::route_length(const std::vector<int> &route) const {
    double d = 0;
    for (std::size_t i = 1; i < route.size(); ++i)
        d += surface_length(nodes_.at(route[i - 1]).base, nodes_.at(route[i]).base);
    return d;
}
} // namespace curved
