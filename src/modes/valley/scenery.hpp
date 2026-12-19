#pragma once
#include "world/landscape_data.hpp"
#include "modes/valley/battlefield.hpp"
#include "modes/valley/landform.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace curved::valley::scenery {

struct Detail {
    const char *visual, *name;
    double radius;
    double max_grade = 0;
    bool landscape_valid() const { return radius>0&&radius<=64&&max_grade>=0&&max_grade<=2; }
};

inline constexpr Detail rime_pine{"valley:rime_pine", "Snow-laden pine", 2.2, .64};
inline constexpr Detail shelf_fir{"valley:shelf_fir", "Shelf fir", 2.2, .62};
inline constexpr Detail ridge_pine{"valley:ridge_pine", "Wind-shaped pine", 1.5, .68};
inline constexpr Detail pine_stand{"valley:pine_stand", "Close-grown fir stand", 4.7, .48};
inline constexpr Detail bare_tree{"core:spooky_tree", "Leafless copse", 3.6, .56};
inline constexpr Detail ledge{"valley:granite_ledge", "Exposed granite strata", 5.3};
inline constexpr Detail scree{"valley:scree", "Ice-crusted shale", 1.9};
inline constexpr Detail gravel{"core:low_scree", "Loose shale", .38};
inline constexpr Detail drift{"valley:wind_drift", "Wind-packed snowbank", 2.5};
inline constexpr Detail brush{"valley:winter_brush", "Winterberry brush", 1.32};
inline constexpr Detail heather{"core:moor_heather", "Overwintering heather", .65};
inline constexpr Detail sedge{"core:moor_sedge", "Dormant sedge", .45};
inline constexpr Detail grass{"core:meadow_tuft", "Dry bunchgrass", .44};
inline constexpr Detail fern{"core:heath_fern", "Evergreen fern", .65};
inline constexpr Detail reeds{"core:bank_rushes", "Frostbrook reeds", .45};
inline constexpr Detail rail{"valley:split_rail", "Weathered split-rail fence", 1.75};
inline constexpr Detail wall{"valley:drystone_wall", "Snow-capped dry stone wall", 1.6};
inline constexpr Detail marker{"valley:waypost", "Painted trail marker", .58};
inline constexpr Detail sled{"valley:supply_sled", "Loaded supply sled", 1.75};
inline constexpr Detail cart{"valley:ore_cart", "Mine cart and ore", 1.8};
inline constexpr Detail ruin{"core:stepping_ruin", "Collapsed roadside masonry", 2.9};
inline constexpr Detail memorial{"core:spooky_grave_cross", "Wayside memorial", .58};
inline constexpr Detail cottage{"core:house", "Pass cottage", 8.1};
inline constexpr Detail shrine{"core:road_shrine", "Wayside chapel", 7.5};
inline constexpr Detail beacon{"valley:burned_tower", "Ruined signal tower", 7.1};
inline constexpr Detail cairn{"core:spooky_spire", "Stone route cairn", .83};

// Contact samples inside the buried part of the granite recipe. Its long
// local X axis follows the contour and the negative Z side faces downhill.
inline const auto rock_bed = authored_landscape_table("valley/authored/scenery-hpp/rock_bed", [] { return std::array<std::array<double, 3>, 7>{{
    {0, -5.5, 0}, {-2.3, -3.7, -.45}, {2.3, -3.5, -.52}, {0, -3.8, -1.60},
    {-.95, -3.6, -1.61}, {1.00, -3.7, -1.58}, {0, -3.7, .85},
}}; });

struct District {
    double end;
    double grove_density, rock_density;
    double pine_size, brush_size;
};

// The woodland thickens on the lower shelves. Exposed switchbacks and the
// high ridge carry shorter pines, more rock, and breaks in the tree line.
inline const auto districts = authored_landscape_table("valley/authored/scenery-hpp/districts", [] { return std::array{
    District{43, .02, .23, .84, .85},   // Frostbrook
    District{268, .63, .22, 1.28, 1.2}, // Lower wood
    District{448, .52, .46, 1.10, 1.1}, // Pine Shelf
    District{609, .48, .36, 1.02, .94}, // High Pass
    District{723, .31, .62, .84, .90},  // Snowline
    District{912, .43, .52, .95, .88},  // Long Ridge
    District{north_limit, .48, .31, 1.12, 1.0}, // Strongholds
}; });

inline constexpr double pi = std::numbers::pi;

class DressPass {
  public:
    explicit DressPass(Battlefield &field) : field_(field), terrain_(field.terrain), space_(terrain_.space()) {
        for (const auto &object : field_.props) {
            reserve_building(object);
            ++instances_[object.visual];
        }
        for (const auto &site : field_.sites)
            reserve(site.flag, 0, 10.5, 10.5, true);
        for (const auto &mount : field_.mounts)
            reserve(mount.position, 0, 5., 5., true);
        for (const auto &home : field_.strongholds) {
            reserve(home.muster, 0, 13, 13, true);
            reserve(home.general, 0, 12, 12, true);
            reserve(home.captain, 0, 7, 7, true);
        }
        reserve_lanes();
    }

    void place() {
        settlements();
        hamlets();
        outer_walls();
        work_yards();
        seed_ = 74191;
        trail_edges();
        seed_ = 45053;
        woodland();
        seed_ = 31571;
        close_woods();
        seed_ = 78439;
        stream_banks();
        seed_ = 21059;
        rock_faces();
        seed_ = 89063;
        boulder_fields();
        seed_ = 71141;
        woodland_infill();
        seed_ = 49231;
        understory();
    }

  private:
    void work_yards();
    void boulder_fields();
    void woodland_infill();
    void understory();

    template<class Sample>
    void scatter(double spacing, double reach, Sample sample) {
        // Jitter a grid in the fixed Fermi chart. The road only bounds the
        // area and clears the walking surface, so the planting cannot form rows along its bends.
        for (double row = -north_limit + 2.; row < north_limit - spacing; row += spacing) {
            const double center = road_center(row + spacing * .5);
            const int first = static_cast<int>(std::floor((center - reach) / spacing));
            const int last = static_cast<int>(std::floor((center + reach) / spacing));
            for (int col = first; col <= last; ++col) {
                const double north = row + spacing * (.16 + .68 * random());
                const double east = spacing * (col + .16 + .68 * random()) - road_center(north);
                if (std::abs(east) <= reach)
                    sample(east, north);
            }
        }
    }

    struct Reserve {
        h3::Vec point;
        h3::Frame axes;
        double east, north, half_east, half_north, reach;
        bool round;
    };

    struct BuildingFootprint {
        std::string_view visual;
        double half_east, half_north;
    };

    struct LaneSample {
        h3::Vec point;
        double north, east, margin;
    };

    void reserve(h3::Vec point, double yaw, double east, double north, bool round = false) {
        point = space_.ground(point);
        const auto fermi = space_.fermi(point);
        const double reach = round ? east : std::hypot(east, north) * 1.01;
        reserves_.push_back({point, space_.frame(point, yaw), fermi[0], fermi[1], east, north, reach, round});
    }

    void reserve_building(const PropPlacement &object) {
        // Include porch, eaves and the space beyond a doorway. Flags, the
        // muster and officers also keep open ground beyond these footprints.
        static const auto footprints = authored_landscape_table("valley/authored/scenery-hpp/footprints", [] { return std::array{
            BuildingFootprint{"core:castle", 12, 15},
            BuildingFootprint{"valley:gatehouse", 10.5, 8},
            BuildingFootprint{"core:watchtower", 8, 9.6},
            BuildingFootprint{"valley:bunker", 6, 13.5},
            BuildingFootprint{"core:wayhouse", 9.5, 9},
            BuildingFootprint{"core:caravan_lodge", 12, 14},
            BuildingFootprint{"core:frontier_hall", 10.5, 15},
            BuildingFootprint{"core:river_forge", 6.5, 10},
            BuildingFootprint{"core:house", 5.5, 8.3},
            BuildingFootprint{"core:road_shrine", 5.4, 7.6},
            BuildingFootprint{"valley:mine", 5, 10.4},
            BuildingFootprint{"valley:bridge_deck", 4.5, 11.5},
            BuildingFootprint{"valley:frostbrook_culvert", 6.0, 6.3},
            BuildingFootprint{"valley:grave_arch", 3.4, 3.2},
            BuildingFootprint{"valley:cinderhold_postern", 7.5, 10},
            BuildingFootprint{"valley:northwatch_watergate", 8.1, 14},
            BuildingFootprint{"valley:frostglass_grotto", 11, 17},
            BuildingFootprint{"valley:muster_cave", 16, 17},
            BuildingFootprint{"valley:cave_gate", 12, 22},
            BuildingFootprint{"valley:stonewake_court", 14.5, 16},
            BuildingFootprint{"valley:winter_pavilion", 4.1, 6.5},
            BuildingFootprint{"valley:tarn_overlook", 3.2, 4.3},
            BuildingFootprint{"valley:burned_tower", 6, 6},
        }; });
        if (!object.enabled || object.visual == "valley:standard")
            return;
        // These new Valley structures are not in the older prepared footprint
        // table. Reserve their complete supported routes, including the bend.
        if (object.visual == "valley:mine_gallery") {
            reserve(object.position, object.yaw, 27. * object.scale, 0., true);
            return;
        }
        if (object.visual == "valley:southern_tower" || object.visual == "valley:southern_hall") {
            reserve(object.position, object.yaw, 12. * object.scale, 13. * object.scale);
            return;
        }
        const auto found = std::ranges::find(footprints, object.visual, &BuildingFootprint::visual);
        const auto size = found == footprints.end() ? BuildingFootprint{"", 2.8, 2.8} : *found;
        const double east = size.half_east * object.scale, north = size.half_north * object.scale;
        reserve(object.position, object.yaw, east, north);
    }

    void reserve_lanes() {
        const auto record = [&](double north, double east, double margin) {
            lanes_.push_back({space_.from_fermi(east, north), north, east, margin});
            max_lane_margin_ = std::max(max_lane_margin_, margin);
        };
        for (double north = -north_limit; north <= north_limit; north += 1.) {
            const double east = road_center(north);
            record(north, east, 4.25);
            for (const bool east_bank : {false, true})
                if (const auto offset = shelf_trail_offset(north, east_bank))
                    record(north, east + *offset, 3.85);
            if (std::abs(north) <= 16.)
                for (const double ford : frostbrook_fords)
                    record(north, frostbrook_ford_east(ford, north), 2.4);
            if (std::abs(north) <= 21.)
                for (const double side : {-1., 1.})
                    record(north, east + side * frostbrook_bridge_east, 2.8);
        }
        for (const auto &trail : frostbrook_approaches()) {
            for (std::size_t i = 1; i < trail.size(); ++i) {
                const auto [ax, az] = trail[i - 1];
                const auto [bx, bz] = trail[i];
                const int panels = static_cast<int>(std::ceil(std::hypot(bx - ax, bz - az)));
                for (int j = 0; j <= panels; ++j) {
                    const double t = static_cast<double>(j) / panels;
                    record(std::lerp(az, bz, t), std::lerp(ax, bx, t), 3.25);
                }
            }
        }
        for (const auto &mine : mine_terraces) {
            const double first = road_center(mine.north), last = mine.east + 9.;
            const int panels = static_cast<int>(std::ceil(last - first));
            for (int i = 0; i <= panels; ++i)
                record(mine.north, std::lerp(first, last, static_cast<double>(i) / panels), 4.5);
        }
        for (const auto &passage : passages()) {
            const double first = passage.knots.front().north, last = passage.knots.back().north;
            const int panels = static_cast<int>(std::ceil(last - first));
            for (int i = 0; i <= panels; ++i) {
                const double north = std::lerp(first, last, static_cast<double>(i) / panels);
                const auto section = passage_section(passage, north);
                // Include the painted verge and the gap between the native
                // ground samples on the curved lane.
                const double margin = passage.half_width + 1.65 + .55 * std::hypot(section.east_per_north, 1.6);
                record(north, section.east, margin);
            }
        }
        std::ranges::sort(lanes_, {}, &LaneSample::north);
    }

    bool lane_reserved(h3::Vec base, double east, double north, double radius) const {
        const double reach = radius + max_lane_margin_;
        auto sample = std::ranges::lower_bound(lanes_, north - reach, {}, &LaneSample::north);
        for (; sample != lanes_.end() && sample->north <= north + reach; ++sample) {
            const double clearance = radius + sample->margin;
            if (std::hypot(east - sample->east, north - sample->north) < clearance &&
                space_.dist(base, sample->point) < clearance)
                return true;
        }
        return false;
    }

    bool reserved(h3::Vec base, double east, double north, double radius) const {
        for (const auto &r : reserves_) {
            const double reach = r.reach + radius;
            // Fermi coordinate differences bound ground distance from below.
            if (std::abs(east - r.east) >= reach || std::abs(north - r.north) >= reach)
                continue;
            if (r.round) {
                if (space_.dist(r.point, base) < reach)
                    return true;
            } else {
                const auto offset = space_.log(r.point, base);
                if (std::abs(space_.dot(offset, r.axes.east)) < r.half_east + radius &&
                    std::abs(space_.dot(offset, r.axes.north)) < r.half_north + radius)
                    return true;
            }
        }
        return false;
    }

    double random() {
        seed_ = seed_ * 1664525u + 1013904223u;
        return seed_ / 4294967296.;
    }

    static const District &district(double north) {
        for (const auto &district : districts)
            if (std::abs(north) < district.end)
                return district;
        return districts.back();
    }

    static bool settled(double north) {
        north = std::abs(north);
        return north < 43 || (north > 280 && north < 326) ||
               (north > 525 && north < 569) || (north > 918 && north < 999);
    }

    static double grove(double east, double north) {
        return .30 * std::sin(north * .037 + std::sin(east * .033) * 1.7) +
               .24 * std::cos(east * .099 + north * .021) + .15 * std::sin(east * .147 - north * .059);
    }

    std::optional<h3::Vec> footing(h3::Vec base, double radius, double verge, double rise = 0.) const {
        base = space_.ground(base);
        const auto fermi = space_.fermi(base);
        const double east = fermi[0], north = fermi[1];
        const double width = std::abs(east - road_center(north));
        if (width + radius >= east_limit || std::abs(north) + radius >= north_limit ||
            terrain_.trail(base) > .16 || reserved(base, east, north, radius) ||
            lane_reserved(base, east, north, radius + verge))
            return {};
        const auto point = terrain_.surface(base);
        const double elevation = space_.height(point);
        if (elevation < terrain_.flood_line() + .14)
            return {};
        // Test the native footprint, including the buffer around solid props,
        // against the main road, shelf paths and cross streets.
        if (width < 47 + radius || rise > 0) {
            for (int i = 0; i < 8; ++i) {
                const double angle = i * pi / 4;
                const auto verge_edge = space_.offset(base, 0, 0, radius + verge, angle);
                if (terrain_.trail(verge_edge) > .16)
                    return {};
                if (rise > 0) {
                    const auto foot = space_.offset(base, 0, 0, radius, angle);
                    if (std::abs(terrain_.height(foot) - elevation) > rise)
                        return {};
                }
            }
        }
        return point;
    }

    bool add(Detail detail, h3::Vec point, double yaw, double scale) {
        // The wide Watch views can include both ends of a scenery belt.
        // Keep placed instances within the renderer's capacity per recipe.
        auto &count = instances_[detail.visual];
        if (count >= 1024)
            return false;
        ++count;
        field_.props.push_back({detail.visual, detail.name, point, yaw, scale});
        return true;
    }

    bool plant(Detail detail, h3::Vec base, double yaw, double scale, double verge, double rise = 0.) {
        const auto point = footing(base, detail.radius * scale, verge, rise);
        if (!point)
            return false;
        if (detail.max_grade > 0) {
            const auto frame = space_.frame(*point);
            const auto grade = [&](h3::Vec axis) {
                const auto high = space_.exp(*point, axis * .75);
                const auto low = space_.exp(*point, axis * -.75);
                return (terrain_.height(high) - terrain_.height(low)) / 1.5;
            };
            if (std::hypot(grade(frame.east), grade(frame.north)) > detail.max_grade)
                return false;
        }
        return add(detail, *point, yaw, scale);
    }

    bool plant(Detail detail, double east, double north, double yaw, double scale,
               double verge, double rise = 0.) {
        return plant(detail, space_.from_fermi(road_center(north) + east, north), yaw, scale, verge, rise);
    }

    double heading(h3::Vec from, h3::Vec to) const {
        const auto axes = space_.frame(from);
        const auto direction = space_.log(from, to);
        return std::atan2(space_.dot(direction, axes.east), space_.dot(direction, axes.north));
    }

    void boundary(Detail detail, double east, double north, int spans, double yaw, double scale) {
        const auto base = space_.ground(field_.road_point(north, east));
        for (int i = 0; i < spans; ++i) {
            const auto point = space_.offset(base, 0, 0, (i - (spans - 1) * .5) * 2. * detail.radius * scale, yaw);
            plant(detail, point, space_.transport_yaw(base, point, yaw - pi / 2), scale, 2.6, .66);
        }
    }

    void settlements() {
        // Frostbrook's work yards stay on the outer banks. Low rushes and
        // gravel trace the water while leaving the two bridge lanes open.
        for (const double side : {-1., 1.}) {
            for (int i = 0; i < 17; ++i) {
                const double east = side * (20.4 + i * .98);
                for (const double bank : {-1., 1.}) {
                    const double north = bank * (3.85 + random() * 2.35);
                    const auto &detail = i % 4 == 0 ? gravel : reeds;
                    plant(detail, east, north, random() * 2 * pi, .72 + .77 * random(), .1);
                }
            }
            for (int i = 0; i < 7; ++i) {
                const double east = side * (22.3 + i * 1.8);
                plant(i % 3 == 0 ? drift : scree, east, side * (5.7 + random() * 1.3),
                      .31 * i, .38 + random() * .36, .5);
            }
        }
        plant({sled.visual, "Crossing keeper's winter stores", sled.radius}, 34, 27, .45, 1., 2., .66);
        boundary(rail, 35.7, 32.6, 3, .08, .90);
        plant(bare_tree, 41.4, 30.7, .22, .86, 2.9);
        plant(bare_tree, 43.5, 34.5, .78, .99, 2.9);
        plant({sled.visual, "Chapel firewood and offerings", sled.radius}, -29.8, -22.1, .8, .76, 1.8, .68);
        plant(memorial, -31.6, -12.8, .8, 1.05, .9);
        plant(memorial, -30.7, -16.1, .8, .91, .9);
        boundary(wall, -32.3, -14.6, 3, .8, .85);
        plant(bare_tree, -37.9, -18.3, .91, .91, 2.9);
        plant(bare_tree, -39.6, -24.7, .58, .82, 2.9);

        for (const double side : {-1., 1.}) {
            const auto at = [&](Detail detail, double east, double station, double yaw, double scale) {
                return plant(detail, side * east, side * station_north(station),
                             yaw + (side < 0 ? pi : 0), scale, 2.1, .72);
            };
            at(cart, 43.6, 6.05, 1.25, 1.);
            at(cart, 43.6, 21.0, -.42, .91);
            at({sled.visual, "Mine pit props and provisions", sled.radius}, 46.7, 19.8, 1.35, .90);
            at(scree, 49.8, 13.8, .72, 1.14);
            at(scree, 49., 17.8, -.1, .88);
            at(scree, 44.9, 8.3, .5, .68);
            at({marker.visual, "Mine tally post", marker.radius}, 46.7, 7.2, .42, 1.08);
            boundary(wall, side * 48.5, side * 23.7, 3, .24, .84);

            plant({sled.visual, "Stores behind the outwork", sled.radius}, side * (-frostbrook_tower_offset - 10.8),
                  side * (frostbrook_tower_north + 2.6), side * .45, 1.1, 2.1, .72);
            boundary(side > 0 ? wall : rail, side * (-frostbrook_tower_offset - 13.),
                     side * (frostbrook_tower_north + 1.1), 4, -.2, .90);
            at({sled.visual, "Muster hall ration sled", sled.radius}, -31.6, 51.7, .42, 1.02);
            at({sled.visual, "Field quartermaster's stores", sled.radius}, 32.2, 55.4, -.7, .91);
            boundary(side > 0 ? rail : wall, side * 32.5, side * station_north(52), 5, .18, .96);
            at({sled.visual, "Smithy's winter provisions", sled.radius}, 25.2, 105.4, -.5, 1.1);
            at({sled.visual, "Garrison provisions", sled.radius}, -19.8, 96.2, -.7, 1.02);
            boundary(wall, side * 32.8, side * station_north(102.9), 6, -.26, 1.);
            boundary(side > 0 ? wall : rail, side * -30.1, side * station_north(109.6), 5, .09, .96);
        }

        // Each waystation has a recognizable approach: old revetments on
        // the climbing bends, timber corrals at lodges, memorials at shrines.
        for (const double side : {-1., 1.}) {
            plant(memorial, side * 27.5, side * 98, .1, 1.06, .7);
            boundary(wall, side * 25.8, side * 94.4, 4, -.75, .88);
            boundary(rail, side * 19.6, side * 142, 5, -.30, .92);
            plant({sled.visual, "Pine Shelf shelter's provisions", sled.radius},
                  side * -40.4, side * 211, .25 * side, .95, 1.9, .65);
            boundary(rail, side * -43.8, side * 211, 5, .42, 1.);
            boundary(wall, side * 24.5, side * 369, 5, 1.04, 1.);
            boundary(wall, side * 28.2, side * 392, 4, 1.09, .94);
            plant(ruin, side * 29.8, side * 384, 1.03, .76, 1.8, .90);
            boundary(rail, side * 26.4, side * 481, 5, .06, .97);
            plant({sled.visual, "High Pass lodge's winter stores", sled.radius},
                  side * 40.9, side * 485, -.1 * side, .94, 1.9, .66);
            plant(marker, side * 24.3, side * 468, .45, 1.04, 1.5, .65);
            plant(memorial, side * -27.8, side * 628, -.7 * side, 1.1, .8);
            plant(memorial, side * -29.9, side * 630, -.6 * side, .80, .8);
            boundary(wall, side * -31.6, side * 642, 4, -.85, .95);
            boundary(wall, side * 18.1, side * 687, 4, -.46, .96);
            plant({sled.visual, "Long Ridge rescue stores", sled.radius},
                  side * 41.1, side * 758, .64 * side, .93, 1.9, .65);
            boundary(rail, side * 42.8, side * 753, 4, .42, .88);
            boundary(wall, side * -26.7, side * 867, 5, .64, .91);
        }
    }

    void hamlets() {
        struct Hamlet {
            const char *name;
            double north, east;
            Detail landmark, stores, fence;
        };
        static const auto sites = authored_landscape_table("valley/authored/scenery-hpp/sites", [] { return std::array{
            Hamlet{"Frostbrook ferryman's cottage", -33, 32, cottage, cart, rail},
            Hamlet{"Frostbrook wood yard", 35, -37, cottage, sled, rail},
            Hamlet{"Whitecap foresters' chapel", 79, 29, shrine, sled, wall},
            Hamlet{"Charcoal burners' cottage", -162, 26, cottage, cart, rail},
            Hamlet{"Pine Shelf logging camp", 185, -29, cottage, sled, rail},
            Hamlet{"Ashwood teamsters' yard", -236, -39, cottage, cart, rail},
            Hamlet{"Quarry workers' cottages", -383, -33, cottage, cart, wall},
            Hamlet{"Upper switchback signal ruins", 399, 42, beacon, sled, wall},
            Hamlet{"High Pass west croft", 480, -28, cottage, sled, rail},
            Hamlet{"Slatebank relief station", -517, 30, cottage, cart, wall},
            Hamlet{"Pilgrims' resting house", 599, -35, cottage, sled, wall},
            Hamlet{"Snowline signal ruins", -674, -39, beacon, cart, wall},
            Hamlet{"Long Ridge trail chapel", 782, 36, shrine, sled, wall},
            Hamlet{"Long Ridge rescue cottage", -809, 34, cottage, sled, rail},
            Hamlet{"Northwatch charcoal store", 897, -29, cottage, cart, rail},
            Hamlet{"Cinderhold outer chapel", -901, -30, shrine, sled, wall},
        }; });
        for (const auto &site : sites) {
            const double side = std::copysign(1., site.east);
            const std::string_view visual = site.landmark.visual;
            for (const double shift : {0., 7., -7., 14.}) {
                const auto base = field_.road_point(site.north + shift, site.east);
                const double yaw = heading(base, field_.road_point(site.north + shift, site.east - side * 18));
                const double scale = visual == beacon.visual ? 1.16 : .79;
                if (!plant({site.landmark.visual, site.name, site.landmark.radius}, base, yaw, scale, 3.2, .53))
                    continue;
                reserve_building(field_.props.back());
                const auto local = [&](double east, double north) {
                    return space_.offset(base, east, 0, north, yaw);
                };
                if (visual == cottage.visual &&
                    plant(cottage, local(11., -3.4), yaw + .28, .71, 2.5, .49))
                    reserve_building(field_.props.back());
                plant(site.stores, local(-7.9, 4.25), yaw - .51, 1.13, 1.95, .60);
                plant(sled, local(7.8, 5.0), yaw + .64, .93, 1.9, .62);
                plant(marker, local(-5.8, 8.65), yaw + .27, 1.02, 1.6, .63);
                plant(ruin, local(-9.1, -3.9), yaw - .20, .77, 1.8, .78);
                for (const double x : {-14.2, -11.1, -8.0, 8.0, 11.1, 14.2})
                    plant(site.fence, local(x, 6.2), yaw, .88, 2.2, .59);
                for (const double x : {-11.8, -7.3, 6.8, 10.7, 14.1}) {
                    plant(brush, local(x, 7.8), yaw + x * .52, 1.38, .55, .64);
                    plant(drift, local(x, -6.8), yaw + .22, 1.22, .65, .61);
                }
                break;
            }
        }
    }

    void outer_walls() {
        struct WallRun {
            double north, east;
            int spans;
            Detail detail;
            bool landscape_valid() const { return spans>=0&&spans<=64&&std::abs(north)<=2048&&std::abs(east)<=2048; }
        };
        static const auto runs = authored_landscape_table("valley/authored/scenery-hpp/runs", [] { return std::array<WallRun, 19>{{
            {-1016, 25, 9, rail}, {-903, 19, 8, wall}, {-817, 21, 9, rail},
            {-744, -19, 8, wall}, {-649, 17, 8, wall}, {-508, -21, 10, rail},
            {-401, 19, 9, wall}, {-306, 38, 10, rail}, {-183, 18, 10, rail},
            {127, 17, 9, rail}, {217, -19, 11, rail}, {343, -18, 8, wall},
            {425, 24, 10, wall}, {519, 21, 10, rail}, {623, -18, 8, wall},
            {740, -20, 11, wall}, {813, 19, 10, rail}, {915, -21, 8, wall}, {1016, -25, 9, rail},
        }}; });
        for (const auto &[north, east, spans, detail] : runs) {
            const auto anchor = field_.road_point(north, east);
            const double yaw = heading(anchor, field_.road_point(north + 4., east));
            // Leave a full gap for traffic between every pair of wall runs.
            for (const double side : {-1., 1.}) {
                const auto end = space_.offset(anchor, 0, 0, side * (spans + 2) * 1.63, yaw);
                const auto coords = space_.fermi(end);
                boundary(detail, coords[0] - road_center(coords[1]), coords[1], spans / 2, yaw, .97);
            }
            if (std::string_view(detail.visual) == wall.visual)
                plant(cairn, east, north, yaw, 1.05, 1.6, .62);
        }
    }

    void trail_edges() {
        for (int i = 0; i < 70; ++i) {
            const double north = -1032. + i * 30. + random() * 4.;
            const double side = i % 2 == 0 ? 1. : -1.;
            const auto at = field_.road_point(north);
            const double yaw = heading(at, field_.road_point(north + 2));
            for (const double edge : {8.4, 10.8, 13.4})
                if (plant(marker, side * edge, north, yaw + (side < 0 ? pi : 0), .89 + random() * .23, 1.5, .63))
                    break;
        }
        // Minor shelf trails branch from the main road. Put markers outside
        // the junctions so the bends still read from a mounted camera.
        for (const double side : {-1., 1.}) {
            for (const auto &[north, east] : {std::array{123., 17.}, {177., 42.}, {243., 32.}, {278., 13.},
                                              {638., -25.}, {703., -40.}, {776., -45.}, {834., -22.}})
                plant(marker, side * east, side * north, .22 * side, 1.12, 1.55, .65);
        }

    }

    void woodland() {
        // Put close-set stands on the inside of selected bends and outside
        // the settlement clearings. The rest of the trees follow the slope
        // and patch field, leaving open pockets in between.
        static const auto groves = authored_landscape_table("valley/authored/scenery-hpp/groves", [] { return std::array<std::array<double, 2>, 14>{{
            {133., -29.}, {173., 42.}, {-129., 33.}, {-225., -46.},
            {407., -26.}, {-386., 32.}, {501., 24.}, {-495., -25.},
            {655., 33.}, {-665., -33.}, {777., -32.}, {-763., 36.},
            {1004., 25.}, {-1005., -31.},
        }}; });
        for (const auto &[north, east] : groves) {
            const auto base = space_.ground(field_.road_point(north, east));
            const double facing = heading(base, field_.road_point(north + 2, east));
            for (int i = 0; i < 12; ++i) {
                const double dx = (i % 3 - 1) * 5.1 + 2 * (random() - .5);
                const double dz = (i / 3 - 1.5) * 5.4 + 3 * (random() - .5);
                const auto p = space_.offset(base, dx, 0, dz, facing);
                const auto &tree = i % 4 == 0 ? rime_pine : shelf_fir;
                const double scale = district(north).pine_size * (.70 + random() * .57);
                if (terrain_.legal(p))
                    plant(tree, p, random() * 2 * pi, scale, 3.4);
            }
        }
        scatter(12.25, 230., [&](double east, double north) {
            const double width = std::abs(east);
            if ((width < 45. && settled(north)) || std::ranges::any_of(groves, [&](const auto &group) {
                    return std::abs(north - group[0]) < 13 && std::abs(east - group[1]) < 17;
                }))
                return;
            const auto &cover = district(north);
            const double stand = grove(east, north);
            const double crest = .30 * std::clamp((width - 83.) / 103., 0., 1.);
            if (random() > cover.grove_density + 1.25 * stand - crest)
                return;
            const double choice = random();
            const bool ridge = width > 82. && choice > .25;
            const auto &tree = ridge ? ridge_pine : choice < .27 ? rime_pine : shelf_fir;
            const double scale = cover.pine_size * (.64 + random() * .80) * (ridge ? 1.32 : 1.);
            plant(tree, east, north, random() * 2 * pi, scale, 3.4);
        });
        // Bare branches frame the farm and upland shelters on opposite banks.
        for (const auto &[north, east] : {std::array{495., 38.}, {-466., -43.}, {572., -39.}, {-322., 42.}}) {
            for (int i = 0; i < 9; ++i)
                plant(bare_tree, east + (i % 3 - 1) * 4.1 + random() * 2, north + (i / 3 - 1) * 5.4 + random() * 2,
                      random() * 2 * pi, .72 + random() * .44, 2.8);
        }
    }

    void close_woods() {
        scatter(17., 208., [&](double east, double north) {
            const auto &cover = district(north);
            if (std::abs(east) < 48. && settled(north))
                return;
            const double patch = grove(east, north);
            if (random() > .41 * cover.grove_density + 1.1 * patch)
                return;
            const double scale = cover.pine_size * (.87 + .58 * random());
            plant(pine_stand, east, north, random() * 2 * pi, scale, 3.5, scale * .93);
        });
    }

    void bedrock(double east, double north, double scale, double angle) {
        const auto base = space_.from_fermi(road_center(north) + east, north);
        const auto ground = footing(base, ledge.radius * scale, 3.3);
        if (!ground)
            return;
        const auto grade = [&](double x, double z) {
            return terrain_.height(space_.offset(base, x, 0, z)) -
                   terrain_.height(space_.offset(base, -x, 0, -z));
        };
        // Orient the long seams across the slope and check the downhill foot
        // as well as the center. The embed margin covers the render mesh's
        // chord approximation to the terrain evaluator.
        const double dx = grade(1., 0.), dz = grade(0., 1.);
        if (std::hypot(dx, dz) > 2.16)
            return;
        const double yaw = std::atan2(dx, dz) + angle;
        constexpr double embed = .68;
        const double height = space_.height(*ground);
        auto anchor = *ground;
        for (int attempt = 0; attempt < 4; ++attempt) {
            double lower = 0;
            for (const auto &[x, y, z] : rock_bed) {
                const auto foot = space_.offset(anchor, x * scale, y * scale, z * scale, yaw);
                lower = std::max(lower, space_.height(foot) - terrain_.height(foot) + embed);
            }
            if (lower < .001) {
                add(ledge, anchor, yaw, scale);
                return;
            }
            const double next_height = space_.height(anchor) - lower;
            if (height - next_height > 2.3 * scale)
                return;
            anchor = space_.lift(base, next_height);
        }
    }

    void stream_banks() {
        // Short banks of embedded stone keep the stream edge distinct from
        // the bridge decks. The bridge and flag reserves clip both ends.
        for (const double east_bank : {-1., 1.}) {
            for (const double north_bank : {-1., 1.}) {
                for (int i = 0; i < 10; ++i) {
                    const double east = east_bank * (22.7 + i * 1.57);
                    const double north = north_bank * (4.65 + .46 * random());
                    bedrock(east, north, .27 + .13 * random(), .31 * (random() - .5));
                    plant(i % 3 == 0 ? scree : reeds, east + .47, north + north_bank * .77,
                          .45 * i, .61 + .39 * random(), .33);
                }
            }
        }
    }

    void rock_faces() {
        for (int row = 0; row < 167; ++row) {
            const double north = -1048. + 12.6 * (row + .70 * random());
            const auto &cover = district(north);
            for (const double side : {-1., 1.}) {
                for (const double bench : {22., 37., 49.}) {
                    if (bench < 45 && settled(north))
                        continue;
                    const double east = side * (bench + 8.4 * (random() - .5));
                    const double patch = grove(east, north);
                    if (random() < cover.rock_density + .13 - .44 * patch)
                        plant(scree, east, north, random() * 2 * pi, .62 + .84 * random(), 1.7, .62);
                }
                for (const double bench : {56., 75., 98., 126., 167., 209.}) {
                    const double contour = 9.2 * std::sin(north * .021 + side * .88 + bench * .057);
                    const double east = side * (bench + contour + 3. * (random() - .5));
                    const double seam = .26 * std::cos(north * .041 + east * .061);
                    if (random() > cover.rock_density + .10 + seam - .37 * grove(east, north))
                        continue;
                    const double scale = .78 + (bench > 88 ? 1.32 : .97) * random();
                    bedrock(east, north, scale, .38 * (random() - .5));
                }
            }
        }
        // Larger overlapping ribs frame the major bends. These use the
        // same buried bed as the smaller shale faces.
        for (const auto &[north, east] : {std::array{161., 73.}, {-152., -82.}, {388., 67.}, {-404., -76.},
                                          {515., -71.}, {-504., 67.}, {660., 93.}, {-720., -87.},
                                          {766., 86.}, {-776., -72.}, {986., 108.}, {-985., -104.}}) {
            for (int i = -1; i <= 1; ++i) {
                const double offset = east + 5.0 * std::sin(i * .9);
                bedrock(offset, north + i * 6.8, 1.68 + .45 * random(), .18 * i);
            }
        }
    }

    Battlefield &field_;
    const Terrain &terrain_;
    const h3::Space &space_;
    std::vector<Reserve> reserves_;
    std::vector<LaneSample> lanes_;
    double max_lane_margin_ = 0;
    std::unordered_map<std::string, unsigned> instances_;
    std::uint32_t seed_ = 91433;
};

} // namespace curved::valley::scenery
