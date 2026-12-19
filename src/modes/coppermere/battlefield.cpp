#include "modes/coppermere/battlefield.hpp"
#include "modes/coppermere/fences.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::coppermere {
namespace {
constexpr double pi = std::numbers::pi;
constexpr std::array pickups{"coppermere:swiftness", "coppermere:renewal", "coppermere:fury"};
constexpr std::array pickup_effects{GroundEffectType::Swiftness, GroundEffectType::Renewal, GroundEffectType::Fury};

double random_unit(std::uint32_t &seed) {
    seed = 1664525U * seed + 1013904223U;
    return (seed >> 8) * (1. / 16777216.);
}
} // namespace

Battlefield::Battlefield(bool grass_blades, std::shared_ptr<const LandscapeContent> content) : terrain(evaluate_landscape(content, [&] { return field_recipe(grass_blades); }), 37541, curvature_radius) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &district = districts[i];
        auto &site = objectives[i];
        site.flag = surface(district.flag);
        site.yard = surface(district.yard);
        site.pickup = surface(district.pickup);
        if (i == forge) {
            const auto &shop = worksites[forge];
            // The surveyed pickup falls inside the smithy. Keep it on the
            // authored workroom floor in the same frame as the walk support.
            site.pickup = space.offset(shop.center.native(space), -.33, .42, .92, worksite_heading(space, shop));
        }
        const auto yaw = heading(site.flag, site.yard);
        site.banner = add("coppermere:banner", district.name, site.flag, yaw);
        site.contested = add("coppermere:contested", district.name, site.flag, yaw, 1, -1, false);
        site.beacon = add("coppermere:banner_beacon", std::string(district.name) + " beacon", site.flag, yaw,
                          1, -1, false);
        const auto lantern = terrain.surface(space.offset(site.yard, 0, 0, 3.4, yaw));
        site.lantern = add("coppermere:yard_lantern", std::string(district.name) + " graveyard", lantern);
        for (std::size_t type = 0; type < pickups.size(); ++type) {
            site.supplies[type] = add(pickups[type], pickup_names[type], site.pickup, yaw, 1, -1, false);
            props[site.supplies[type]].ground_effect = {pickup_effects[type], supply_reach};
        }
    }
    for (const auto &crossing : crossings) {
        add(crossing.visual, crossing.name, crossing.center.native(space), crossing.yaw, crossing.scale);
    }
    place_camps();
    place_worksites();
    place_upper_structures();
    place_interior_details();
    place_outcrops();
    place_details();
    place_trees();
    place_landscape();
    place_survey_scenery(false);
    place_verges();
}

h3::Vec Battlefield::surface(double east, double north) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.surface(Location{east, north, 0}.native(terrain.space()));
}

double Battlefield::heading(h3::Vec from, h3::Vec toward) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto ray = space.log(from, toward);
    const auto frame = space.frame(from);
    return std::atan2(space.dot(ray, frame.east), space.dot(ray, frame.north));
}

std::size_t Battlefield::add(std::string visual, std::string name, h3::Vec point, double yaw, double scale,
                             int team, bool enabled) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    props.push_back({std::move(visual), std::move(name), point, yaw, scale, team, enabled});
    return props.size() - 1;
}

void Battlefield::place_camps() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &camp = camps[team];
        auto &start = starts[team];
        start.gate = surface(camp.gate);
        start.muster = surface(camp.muster);
        start.yard = surface(camp.yard);
        start.exit_road = surface(camp.road);
        start.yaw = heading(start.gate, start.exit_road);
        start.barrier = add("coppermere:gate", "Starting gate", start.gate, start.yaw, 1, int(team));
        const auto local = [&](double east, double north) {
            return terrain.surface(space.offset(start.gate, east, 0, north, start.yaw));
        };
        const auto fence = [&](h3::Vec from, h3::Vec to) {
            from = space.ground(from);
            to = space.ground(to);
            const int panels = std::max(1, static_cast<int>(std::lround(space.dist(from, to) / camp_rail_length)));
            for (int i = 0; i < panels; ++i) {
                const auto a = terrain.surface(space.interpolate(from, to, static_cast<double>(i) / panels));
                const auto b = terrain.surface(space.interpolate(from, to, static_cast<double>(i + 1) / panels));
                const auto center = space.interpolate(a, b, .5);
                const auto yaw = heading(center, b) - pi * .5;
                const auto scale = (space.dist(a, b) + .12) / camp_rail_length;
                const auto fit = fit_fence(terrain, center, yaw, scale, camp_rail_length * .5,
                                           team == 0 ? "coppermere:camp_rail" : "coppermere:company_rail");
                add(fit.visual, "Camp iron railing", fit.position, yaw, scale);
            }
        };
        const auto &hall = camp_halls[team];
        const auto center = camp_hall_origin(space, hall);
        const auto yaw = worksite_heading(space, hall);
        for (const double side : {-1., 1.}) {
            const auto pillar = local(11.1 * side, 0);
            add("coppermere:gatepost", "Gate pillar", pillar, start.heading(terrain, pillar), 1, int(team));
            const auto open_leaf = local(10.8 * side, -5.0);
            start.open_leaves[side > 0] =
                add("coppermere:gate_leaf", "Open gate leaf", open_leaf,
                    start.heading(terrain, open_leaf) + pi * .5, 1, int(team), false);
            const auto perimeter = camp_perimeter_side(space, team, side, start.gate, start.yaw, center, yaw);
            fence(local(side * 11.63, 0), perimeter.front());
            for (std::size_t i = 1; i < perimeter.size(); ++i)
                fence(perimeter[i - 1], perimeter[i]);
            add("coppermere:camp_lamp", "Gate lantern", local(side * 9.2, -3.7), start.yaw);
            add("coppermere:thorn", "Camp undergrowth", local(side * 16.0, -23.), side * .4, 1.3);
            add("coppermere:barrel", "Camp supplies", local(side * 14.4, -20.8), side * .18, .93);
        }
        add(hall.visual, hall.name, center, yaw, 1., int(team));
        const auto tree = terrain.surface(space.offset(center, -15.8, 0, 13., yaw));
        if (team == 0)
            add("coppermere:bank_alder", "Hall tree", tree, yaw + .54, 1.38);
        const auto oak = terrain.surface(space.offset(center, 20.5, 0, -8., yaw));
        if (team == 0)
            add("coppermere:meadow_oak", "Hillside oak", oak, yaw - .48, 1.03);
        add("coppermere:yard_lantern", "Camp graveyard", terrain.surface(space.offset(start.yard, 3, 0, 2)),
            start.yaw, 1.05, int(team));
        for (const double side : {-1., 1.}) {
            mounts.push_back({local(side * 15, -13.5), start.yaw - side * pi * .52});
            add("coppermere:banner", "Camp standard", local(side * 13.2, 2), start.yaw, .9, int(team));
        }
    }
}

void Battlefield::place_fence(std::span<const Location> posts, const char *name) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    for (std::size_t i = 1; i < posts.size(); ++i) {
        const auto from = surface(posts[i - 1]), to = surface(posts[i]);
        const double rise = space.height(to) - space.height(from);
        if (std::abs(rise) > 1.4)
            continue;
        const auto center = terrain.surface(space.interpolate(from, to, .5));
        const auto yaw = heading(center, to) - pi * .5;
        const auto scale = space.dist(from, to) / 6.2;
        const auto fit = fit_fence(terrain, center, yaw, scale, 3.1, "coppermere:farm_fence");
        add(fit.visual, name, fit.position, yaw, scale);
    }
}

void Battlefield::place_worksites() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto local = [&](std::size_t i, double x, double z, double yaw = 0.) {
        return terrain.surface(space.offset(objectives[i].flag, -x, 0, z, -yaw));
    };
    const auto place = [&](const Worksite &site) {
        const auto center = site.center.native(space);
        add(site.visual, site.name, center, worksite_heading(space, site));
    };
    const auto beside = [&](std::size_t i, double x, double z) {
        const auto &site = worksites[i];
        const auto center = site.center.native(space);
        const auto yaw = worksite_heading(space, site);
        return terrain.surface(space.offset(center, x, 0, z, yaw));
    };
    for (const auto &site : worksites)
        place(site);
    for (const auto &site : farm_outbuildings)
        place(site);
    for (const auto &section : mine_sections) {
        const auto center = mine_section_origin(space, section);
        add(section.visual, section.name, center, mine_section_heading(space, center));
    }
    mounts.push_back({surface(-193, 120), -pi * .4});
    mounts.push_back({surface(-170, 120), -pi * .51});
    add("coppermere:trough", "Stable trough", surface(-178.2, 115.9), .12, 1.06);
    add("coppermere:trough", "Stable trough", surface(-191.7, 118.2), .22, .79);
    add("coppermere:bucket", "Stable bucket", beside(stable, 5.65, 7.0), -.49, 1.15);
    add("coppermere:barrel", "Stable water barrel", beside(stable, 7.6, 4.9), .42, .84);
    add("coppermere:hayrick", "Stable hayrick", beside(stable, -8.7, 5.4), -.43, 1.03);
    add("coppermere:hay", "Stable hay", beside(stable, -8.1, 3.55), -.11, .94);
    add("coppermere:crate", "Tack chest", beside(stable, 7.2, 6.1), -.63, .95);
    constexpr std::array mill_approach_fence{
        Location{-187.9, 75.1, 0}, Location{-186.2, 71.0, 0}, Location{-184.3, 66.8, 0},
    };
    place_fence(mill_approach_fence, "Bank fence");
    add("coppermere:ore", "Forge stock", surface(16, -16), .61, 1.2);
    add("coppermere:thorn", "Forge scrub", beside(forge, -9.0, 8.37), .72, 1.36);
    add("coppermere:thorn", "Forge scrub", beside(forge, -10.89, 7.2225), -.63, 1.05);
    add("coppermere:thorn", "Forge scrub", beside(forge, 7.29, 9.855), .33, 1.11);
    add("coppermere:barrel", "Quench barrel", beside(forge, 4.23, 10.125), .28, .99);
    const auto field = farm_field.native(space);
    const auto farmhouse = worksites[farm].center.native(space);
    const auto silo = farm_silo.center.native(space);
    const auto pump = farm_windpump.center.native(space);
    const auto field_at = [&](double x, double z) {
        return terrain.surface(space.offset(field, x, 0, z, field_yaw));
    };
    const auto clear_crop = [&](h3::Vec point) {
        return space.dist(point, farmhouse) >= 11. && space.dist(point, silo) >= 4.5 &&
               space.dist(point, pump) >= 4. && space.dist(point, objectives[farm].flag) >= 4.8;
    };
    for (int row = 0; row < 12; ++row) {
        const double across = (row - 5.5) * row_spacing;
        for (int cell = 0; cell < 24; ++cell) {
            if ((row * 17 + cell * 13) % 19 < 3)
                continue;
            const double along = (cell - 11.5) * 1.22 + ((row + 2 * cell) % 5 - 2) * .15;
            const auto point = field_at(across + ((row + cell) % 3 - 1) * .17, along);
            if (!clear_crop(point))
                continue;
            add("coppermere:crop", "Grain stubble", point, field_yaw + ((cell * 7 + row) % 7 - 3) * .04,
                .67 + ((cell + 3 * row) % 7) * .055);
        }
    }
    // The surveyed legacy field reads as furrowed soil with sparse stubble;
    // the former bright pumpkin patch overwhelmed that terrain silhouette.
    add("coppermere:hayrick", "Harvest hayrick", surface(188.2, -157.8), .57, 1.35);
    add("coppermere:hay", "Harvest bale", beside(farm, -8.9, 4.9), -.46, 1.05);
    add("coppermere:crate", "Harvest crate", beside(farm, -9.4, -2.4), .66, 1.13);
    add("coppermere:barrel", "Farm barrel", beside(farm, 8.6, 3.6), -.53, .99);

    add("coppermere:mill_hoist", "Timber hoist", beside(mill, 13.6, -.75), worksite_heading(space, worksites[mill]));
    add("coppermere:mine_cart", "Mine handcart", surface(mine_cart_bench), -.71, 1.15);
    add("coppermere:empty_mine_cart", "Empty ore cart", surface(149.7, 142.9), .82, 1.28);
    add("coppermere:barrel", "Mine barrel", beside(mine, -7.15, 6.55), -.21, 1.09);
    add("coppermere:barrel", "Mine barrel", beside(mine, -8.15, 5.7), .42, .76);
    add("coppermere:crate", "Ore crate", beside(mine, 10.3, 6.4), -.38, 1.0);
    add("coppermere:barrel", "Mine barrel", local(mine, -8.2, -5.9), .61, .81);
    add("coppermere:ore", "Ore heap", local(mine, -8.9, -6.6), -.33, 1.32);
    add("coppermere:ore", "Ore heap", beside(mine, -8.8, 3.8), .36, 1.38);
    add("coppermere:thorn", "Mine scrub", beside(mine, 10.1, 8.7), .83, 1.21);
    add("coppermere:thorn", "Mine scrub", surface(126.4, 126.1), .48, .99);
    add("coppermere:pit_hoist", "Pit hoist", beside(mine, -10.4, -1.65), -.64, 1.18);
}

void Battlefield::place_outcrops() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    struct Outcrop {
        std::string_view visual;
        double east, north, yaw, scale;
    };
    constexpr std::string_view shelf = "coppermere:rock", cliff = "coppermere:cliff_rock";
    constexpr std::array outcrops{
        // Low, separate shoulders around the west crossing and Stable fence.
        Outcrop{shelf, -209.7, 100.1, -.45, 1.25}, Outcrop{shelf, -190.5, 99.1, .45, 1.34},
        Outcrop{shelf, -204.7, 83.3, .22, 1.43}, Outcrop{shelf, -188.1, 82.0, -.29, 1.48},
        Outcrop{shelf, -179.1, 87.0, .24, 1.44}, Outcrop{shelf, -170.0, 89.5, -.51, 1.35},
        Outcrop{shelf, -182.0, 107.6, -.67, 1.33}, Outcrop{shelf, -165.1, 111.4, .48, 1.57},
        Outcrop{cliff, -152.6, 133.1, .72, 1.52}, Outcrop{shelf, -144.4, 135.8, -.37, 1.43},
        // The island roads pass between rock shoulders before reaching the forge.
        Outcrop{cliff, -12.9, 89.8, -.49, 1.19}, Outcrop{cliff, 11.9, 86.2, .86, 1.18},
        Outcrop{shelf, -23.0, 80.5, .13, 1.51}, Outcrop{shelf, 17.8, 79.0, -.52, 1.42},
        Outcrop{cliff, -18.7, 72.2, -.18, 1.71}, Outcrop{shelf, 15.7, 65.3, .29, 1.62},
        Outcrop{cliff, -12.6, -80.2, .82, 1.41}, Outcrop{cliff, 18.7, -83.1, -.35, 1.53},
        Outcrop{shelf, -29.9, -64.8, .41, 1.54}, Outcrop{shelf, -52.3, -28.7, -.12, 1.7},
        // Taller fractured slabs follow the Mill cleft and leave its grass lane open.
        Outcrop{cliff, -207.9, -35.4, -.26, 1.69}, Outcrop{cliff, -177.6, -39.9, .58, 1.88},
        Outcrop{cliff, -207.1, -49.7, .54, 1.89}, Outcrop{cliff, -173.6, -52.3, -.52, 1.75},
        Outcrop{cliff, -196.6, -66.5, -.21, 1.49}, Outcrop{shelf, -166.9, -69.2, .25, 1.69},
        Outcrop{shelf, -149.6, -103.6, .77, 1.27}, Outcrop{shelf, -120.0, -109.3, -.42, 1.23},
        // A shallow rock apron protects the field, with banks behind the mine mouth.
        Outcrop{shelf, 100.9, -117.7, .86, 1.82}, Outcrop{shelf, 116.1, -111.6, .42, 1.64},
        Outcrop{shelf, 130.4, -102.6, -.48, 1.3}, Outcrop{shelf, 190.7, -132.9, -.79, 1.38},
        Outcrop{cliff, 169.4, 149.2, .29, 1.66}, Outcrop{cliff, 188.5, 148.3, -.19, 1.51},
        Outcrop{cliff, 162.5, 149.3, -.66, 1.48}, Outcrop{shelf, 158.7, 145.8, .43, 1.38},
        Outcrop{shelf, 174.8, 124.2, .66, 1.13}, Outcrop{shelf, 159.2, 141.5, -.29, 1.21},
        Outcrop{shelf, 123.0, 131.6, .62, 1.46}, Outcrop{shelf, 130.5, 137.2, .47, 1.24},
        Outcrop{cliff, 119.9, 104.4, -.19, 1.61}, Outcrop{shelf, 128.4, 98.8, .79, 1.51},
        // Broken stone toes at the lake and the foot of the Mill escarpment.
        Outcrop{shelf, -156.0, 108.4, .51, 1.35}, Outcrop{shelf, -131.6, 112.8, -.28, 1.72},
        Outcrop{shelf, -105.5, 118.9, -.72, 1.42}, Outcrop{shelf, -99.2, 119.7, -.29, .89},
        Outcrop{shelf, -62.8, 125.7, .3, 1.42}, Outcrop{shelf, -27.8, 124.7, .81, 1.28},
        Outcrop{shelf, 20.0, 122.1, -.7, 1.17}, Outcrop{shelf, 48.2, 109.7, .25, 1.35},
        Outcrop{cliff, -73.2, 39.8, -.22, 1.44}, Outcrop{shelf, -81.0, 26.7, .31, 1.42},
        Outcrop{shelf, -84.2, -15.0, .66, 1.28}, Outcrop{shelf, -57.8, -81.3, -.31, 1.59},
        Outcrop{shelf, 52.6, -65.2, .47, 1.32}, Outcrop{cliff, 67.1, -52.3, -.31, 1.22},
        Outcrop{cliff, -152.9, -79.0, .47, 1.92}, Outcrop{cliff, -138.7, -86.7, -.15, 1.78},
        Outcrop{cliff, -117.5, -103.9, .79, 1.57}, Outcrop{shelf, -102.9, -110.0, .19, 1.49},
        Outcrop{shelf, 58.6, -125.3, -.45, 1.50}, Outcrop{shelf, 79.1, -120.7, .68, 1.33},
        Outcrop{shelf, 105.4, -108.6, .31, .98}, Outcrop{shelf, 145.8, -107.2, -.75, 1.08},
        Outcrop{cliff, 213.6, -62.4, .77, 1.32}, Outcrop{shelf, 225.6, -63.0, -.32, 1.23},
        Outcrop{shelf, 230.5, -76.0, .73, 1.32}, Outcrop{shelf, 209.6, -74.6, .41, .94},
        Outcrop{cliff, 166.5, 26.3, .66, 1.35}, Outcrop{cliff, 190.7, 34.7, -.19, 1.61},
        Outcrop{shelf, 191.4, -46.1, -.49, 1.32}, Outcrop{shelf, 204.7, -47.4, .49, .98},
    };
    const auto &space = terrain.space();
    for (const auto &rock : outcrops) {
        const auto ground = surface(rock.east, rock.north);
        const double inset = rock.scale * (rock.visual == cliff ? 2.39 : 1.23) +
                             (terrain.legal(ground) ? 0. : rock.scale * 1.15);
        add(std::string(rock.visual), "Rock shoulder", space.offset(ground, 0, -inset, 0), rock.yaw, rock.scale);
    }
}

void Battlefield::place_trees() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    place_survey_scenery(true);
}

void Battlefield::place_verges() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    struct Patch {
        double east, north, radius, yaw;
    };
    constexpr std::array patches{
        Patch{-207.0, 80.9, 6.6, .52}, Patch{-190.8, 77.2, 7.3, -.16}, Patch{-209.0, 104.3, 6.2, .82},
        Patch{-211.2, 115.6, 8.3, .25}, Patch{-184.9, 115.8, 5.9, .18}, Patch{-162.9, 119.8, 6.9, -.5},
        Patch{-160.0, 153.0, 7.7, .1}, Patch{-145.9, 144.1, 9.6, .48},
        Patch{-10.8, 86.1, 6.8, .43}, Patch{12.9, 78.1, 7.2, -.19}, Patch{4.5, 62.5, 8.4, -.31},
        Patch{-46.3, -10.8, 7.3, -.67}, Patch{-25.2, -11.7, 7.8, -.38}, Patch{7.5, -16.7, 6.3, .27},
        Patch{-16.9, -54.2, 8.1, -.34}, Patch{15.9, -83.0, 7.9, .22},
        Patch{-204.3, -43.1, 6.5, .15}, Patch{-181.4, -50.6, 6.8, -.56}, Patch{-180.5, -75.6, 6., .34},
        Patch{-148.0, -107.4, 7.2, .8}, Patch{-128.8, -112.0, 7.2, -.3}, Patch{-151.7, -137.1, 7.5, .34},
        Patch{-154.9, -121.8, 7.4, .61}, Patch{-133.4, -141.9, 9.7, -.42},
        Patch{128.2, -147.3, 6.8, -.26}, Patch{134.8, -163.4, 8.3, .46}, Patch{114.6, -132.3, 6.3, -.18},
        Patch{196.9, -115.8, 9.1, -.32}, Patch{224.3, -159.1, 8.4, .26}, Patch{252.6, -186.1, 10.4, .37},
        Patch{129.5, 126.1, 7.4, .43}, Patch{146.5, 127.3, 6.8, -.29}, Patch{151.3, 115.7, 6.8, .79},
        Patch{160.1, 123.3, 5.8, -.56}, Patch{113.5, 121.0, 7.1, .45}, Patch{153.7, 95.5, 9.1, -.52},
    };
    const auto &space = terrain.space();
    std::uint32_t seed = 549327;
    for (const auto &patch : patches) {
        const auto center = surface(patch.east, patch.north);
        for (int i = 0; i < 46; ++i) {
            const double r = patch.radius * std::sqrt(random_unit(seed));
            const double angle = 2 * pi * random_unit(seed);
            const auto point = terrain.surface(space.offset(center, r * std::sin(angle), 0,
                                                              r * std::cos(angle) * .74, patch.yaw));
            const auto [west, north, height] = space.fermi(point);
            if (in_crop_field(-west, north) || terrain.trail(point) > .59 || !terrain.legal(point) ||
                in_worksite(point, mill, 10.7, 7.8) || in_worksite(point, mine, 7.35, 7.6) ||
                terrain.flooded(space.ground(point), height))
                continue;
            const double kind = random_unit(seed);
            const char *visual = kind < .09 ? "core:heath_fern" : kind < .15 ? "core:low_scree" :
                                 kind < .35 ? "core:moor_sedge" : "coppermere:field_grass";
            const double yaw = 2 * pi * random_unit(seed), scale = .87 + 1.05 * random_unit(seed);
            if (kind < .15 || terrain.recipe().layout->grass_blades)
                add(visual, "Verge growth", space.offset(point, 0, -.07, 0), yaw, scale);
        }
    }
}

bool Battlefield::in_worksite(h3::Vec point, std::size_t site, double width, double depth) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto &worksite = worksites[site];
    const auto center = worksite.center.native(space);
    if (space.dist(point, center) > 17.)
        return false;
    const auto axes = space.frame(center, worksite_heading(space, worksite));
    const auto local = space.log(center, point);
    return std::abs(space.dot(local, axes.east)) < width && std::abs(space.dot(local, axes.north)) < depth;
}

void Battlefield::place_landscape() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    std::array<h3::Vec, worksites.size() + farm_outbuildings.size()> buildings;
    for (std::size_t i = 0; i < worksites.size(); ++i)
        buildings[i] = space.ground(worksites[i].center.native(space));
    for (std::size_t i = 0; i < farm_outbuildings.size(); ++i)
        buildings[worksites.size() + i] = space.ground(farm_outbuildings[i].center.native(space));
    std::uint32_t seed = 45997;
    const auto random = [&] { return random_unit(seed); };
    const auto settled = [&](h3::Vec ground) {
        for (const auto building : buildings)
            if (space.dist(ground, building) < 16.)
                return true;
        for (const auto &site : objectives)
            if (space.dist(ground, space.ground(site.flag)) < 32 ||
                space.dist(ground, space.ground(site.yard)) < 20 ||
                space.dist(ground, space.ground(site.pickup)) < 12)
                return true;
        for (const auto &start : starts)
            if (space.dist(ground, space.ground(start.gate)) < 59)
                return true;
        return in_camp_hall(space, ground);
    };
    for (double north = -247; north <= 264; north += 13.5)
        for (double east = -360; east <= 378; east += 13.5) {
            const double x = east + 10. * (random() - .5), z = north + 10. * (random() - .5);
            const auto ground = Location{x, z, 0}.native(space);
            const auto sample = terrain.scenery_sample(ground);
            if (sample.water || sample.road || terrain.trail(ground) > .04 || settled(ground) ||
                in_crop_field(x, z))
                continue;
            const double yaw = 2 * pi * random();
            if (sample.walkable && random() < .085) {
                const double scale = .65 + random() * 1.36;
                const auto bed = space.lift(ground, sample.height - scale * .77);
                add("coppermere:rock", "Weathered outcrop", bed, yaw, scale);
            }
        }
    if (terrain.recipe().layout->grass_blades)
        for (const auto &node : terrain.nodes())
            if (node.sample.water && random() < .065 && terrain.trail(node.base) < .1 &&
                node.sample.height >= terrain.water_level_at(node.base) - .45)
                add("coppermere:reeds", "Shore reeds", node.point, 2 * pi * random(), 1.2 + random() * .64);


}

} // namespace curved::coppermere
