#include "modes/valley/match.hpp"
#include "modes/valley/landform.hpp"
#include "modes/valley/source_survey.hpp"
#include "modes/valley/source_triangles.hpp"
#include "modes/valley/source_layout.hpp"
#include "modes/valley/source_banners.hpp"
#include "modes/valley/source_north.hpp"
#include "modes/valley/source_south.hpp"
#include "modes/valley/source_bridge.hpp"
#include "modes/valley/source_towers.hpp"
#include "valley_stair_probe.hpp"
#include "valley_source_bunker_probe.hpp"
#include "valley_south_bridge_probe.hpp"
#include "valley_source_tower_probe.hpp"
#include "ai/combat_learner.hpp"
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace curved;
using namespace curved::valley;

namespace {
void require(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

void advance(Match &match, std::uint64_t ticks) {
    for (std::uint64_t i = 0; i < ticks; ++i)
        match.step();
}

Handle soldier(const Match &match, int team) {
    const auto &world = match.world();
    const auto &status = match.teams()[team];
    for (const auto handle : world.actors())
        if (const auto *actor = world.inspect(handle);
            actor && actor->faction == team && handle != status.captain && handle != status.general &&
            std::find(status.marshals.begin(), status.marshals.end(), handle) == status.marshals.end())
            return handle;
    return {};
}

void place(World &world, Handle actor, h3::Vec point) {
    const auto &terrain = world.terrain();
    for (const double radius : {0., 1.4, 2.8, 4.2})
        for (int j = 0; j < 8; ++j) {
            const auto p = terrain.surface(terrain.space().offset(point, radius, 0, 0, j * .7853981634));
            if (world.teleport(actor, p))
                return;
        }
    throw std::runtime_error("No clear test footing at objective");
}

void channel(Match &match, const Battlefield &field, std::size_t site) {
    place(match.world(), match.world().possessed(), field.sites[site].flag);
    require(match.nearby_flag() == site && match.interact(), "flag interaction was rejected");
    advance(match, channel_ticks);
}

void require_wards(const Match &match, int team, unsigned standing) {
    const auto &status = match.teams()[team];
    const auto *general = match.world().inspect(status.general);
    require(general && status.standing_towers == standing &&
                std::abs(general->values.effective(Value::DamageTakenMultiplier) - std::pow(.80, standing)) <
                    .0001 &&
                std::abs(general->values.effective(Value::DamageMultiplier) - (1 + .125 * standing)) < .0001,
            "general ward count or combat scaling disagrees with standing towers");
}

void pass_routes(const Battlefield &field) {
    const auto metrics = field.measure_routes();
    require(metrics.length >= 2100 && metrics.width >= 500 && metrics.footprint_area > 1'000'000,
            "the pass provides a kilometre-scale native battlefield");
    require(metrics.keep_distance > 1880 && metrics.keep_distance < 1970 &&
                metrics.road_distance > 1.45 * metrics.keep_distance &&
                metrics.shortest_ground_route > 1.15 * metrics.keep_distance && metrics.blocked_direct_samples > 300,
            "both the signed road and shortest terrain route detour around the ridges");
    require(metrics.road_walkable && metrics.max_road_grade < .18 && metrics.road_rise > 45 &&
                metrics.highest_ridge > metrics.road_rise + 50 &&
                metrics.road_distance > 1.01 * metrics.road_chart_distance,
            "the main road gains altitude on a walkable grade in the native curved terrain");
    std::cout << "Pass: " << metrics.keep_distance << " m between generals, " << metrics.road_distance
              << " m signed road, " << metrics.shortest_ground_route << " m terrain route, "
              << 100 * metrics.max_road_grade << "% maximum road grade\n";
}

void source_landmark_relationships(const Battlefield &field) {
    const auto &space = field.terrain.space();
    const auto tower = [&](int team, int index) {
        const auto &site = field.sites[field.strongholds[team].towers[index]];
        return field.props[site.tower].position;
    };
    const auto north_general = space.fermi(field.strongholds[0].general);
    const auto south_general = space.fermi(field.strongholds[1].general);
    const auto south_bunker = tower(0, 2), north_bunker = tower(0, 3);
    const auto east_tower = tower(1, 2), west_tower = tower(1, 3);
    const auto north_mine = field.sites[field.strongholds[0].mine].flag;
    const auto south_mine = field.sites[field.strongholds[1].mine].flag;
    const auto nb = space.fermi(north_bunker), sb = space.fermi(south_bunker);
    const auto et = space.fermi(east_tower), wt = space.fermi(west_tower);
    const auto nm = space.fermi(north_mine), sm = space.fermi(south_mine);
    require(north_general[1] > south_general[1] && nb[1] > sb[1] &&
                et[0] > wt[0] && et[1] < wt[1],
            "source north/south factions, bunker order and east/west tower order");
    require(nm[1] > north_general[1] && nm[0] > north_general[0] &&
                sm[1] > south_general[1] && sm[0] < south_general[0],
            "the northern mine is northeast and the southern mine northwest of their generals");
    const double bunker_distance = space.dist(space.ground(north_bunker), space.ground(south_bunker));
    const double tower_distance = space.dist(space.ground(east_tower), space.ground(west_tower));
    const double north_distance = space.dist(space.ground(north_mine), space.ground(field.strongholds[0].general));
    const double south_distance = space.dist(space.ground(south_mine), space.ground(field.strongholds[1].general));
    // AreaPOI marker distances are planar source units, scaled by .91 to fit
    // the existing general spacing. These native measurements are H2 geodesics.
    require(std::abs(bunker_distance - .91 * std::hypot(96.505, 47.633)) < 20. &&
                std::abs(tower_distance - .91 * std::hypot(23.75, 59.273)) < 15. &&
                std::abs(north_distance - .91 * std::hypot(71.321, 319.199)) < 20. &&
                std::abs(south_distance - .91 * std::hypot(423.988, 24.339)) < 20.,
            "adapted landmark separations remain near the uniformly scaled source markers");
    std::cout << "Source landmark ground distances: bunkers " << bunker_distance << ", towers " << tower_distance
              << ", northern mine " << north_distance << ", southern mine " << south_distance << " m\n";
}

void source_survey_grid(const Catalog &catalog) {
    const SourceTriangles source(catalog.landscape_content);
    for (const auto &[east, north, expected] : {
             std::array{-239.0018, 1046.665, 123.470174},
             std::array{-30.207, -1046.665, 91.205887},
             std::array{80.197, 1117.986, 58.728861},
             std::array{-54.546, -622.677, 75.902191}}) {
        const auto sample = source.sample(east, north);
        require(sample.state == SourceTriangleState::Ground && sample.height &&
                    std::abs(*sample.height - expected) < .0001,
                "source triangle interpolation preserves off-grid retained heights");
    }
    const auto hole = source.sample(192., -1123.765);
    const auto boundary = source.sample(193.75, -1125.765);
    require(hole.state == SourceTriangleState::Hole && hole.height &&
                std::abs(*hole.height - 83.141369) < .0001 &&
                boundary.state == SourceTriangleState::Ground && boundary.height &&
                std::abs(*boundary.height - 84.354519) < .0001 &&
                source.sample(9750., 10324.235).state == SourceTriangleState::Missing,
            "source holes, cell boundaries and missing terrain remain distinct observations");
    const auto north_cave = source.sample(246.83724, 1113.59991);
    const auto south_cave = source.sample(292.31185, -1059.71161);
    const auto expanded = source.sample(415., -1059.71161);
    require(north_cave.state == SourceTriangleState::Hole && north_cave.height &&
                std::abs(*north_cave.height - 105.52314955) < .0001 &&
                south_cave.state == SourceTriangleState::Hole && south_cave.height &&
                std::abs(*south_cave.height - 54.66814622) < .0001 &&
                expanded.state == SourceTriangleState::Ground && expanded.height &&
                std::abs(*expanded.height - 118.15937142) < .0001,
            "expanded source crop retains both cave-pivot hole states and the eastern terrain");
    const Terrain terrain(source_survey_recipe(catalog.landscape_content), 41029, source_survey_curvature);
    const auto &space = terrain.space();
    for (const auto &[east, north, expected] : {
             std::array{-240., 1044.235, 118.252983},
             std::array{-32., -1043.765, 91.205887},
             std::array{80., 1116.235, 58.584755},
             std::array{-56., -619.765, 75.645729},
             std::array{-136., 124.235, 78.442009}}) {
        const auto at = space.from_fermi(east, north);
        require(std::abs(terrain.height(at) - expected) < .002,
                "source survey retains its measured grid heights in native coordinates");
    }
    const auto north_general = space.from_fermi(-239.0018, 1046.665);
    const auto south_general = space.from_fermi(-30.207, -1046.665);
    const double native = space.dist(north_general, south_general);
    for (double east : {-400., -400. + (25. / 6.) * 229.})
        for (double north : {-1425.765, -1425.765 + (25. / 6.) * 697.}) {
            const auto corner = space.from_fermi(east, north);
            require(source.sample(east, north).state != SourceTriangleState::Missing &&
                        space.dist(h3::origin(), corner) < 1650.,
                    "each expanded source-grid corner is covered by the native map radius");
        }
    require(std::abs(native - 2120.52648) < .02 && terrain.nodes().size() == 44165,
            "source survey uses the measured 1:1 Fermi fit and complete sampling grid");
    const SourceLayout layout(catalog.landscape_content);
    const SourceBanners banners(catalog.landscape_content);
    require(SourceLayout::role(SourceAnchor::VanndarSpawn) == SourceAnchorRole::ReconstructedGeneralSpawn &&
                SourceLayout::role(SourceAnchor::IrondeepMine) == SourceAnchorRole::ClientAreaPoiMarker,
            "source marker and reconstructed spawn roles stay distinct");
    for (unsigned i = 0; i < 15; ++i)
        require(banners.get(space, static_cast<SourceAnchor>(i)).has_value(),
                "every reconstructed graveyard or tower banner has its own anchor");
    const auto upper_banner = banners.get(space, SourceAnchor::EastFrostwolfTower);
    require(upper_banner && std::abs(upper_banner->source_xyz[2] - 113.867) < .001 &&
                std::abs(layout.source_xyz(SourceAnchor::EastFrostwolfTower)[2] - 91.099) < .002 &&
                !banners.get(space, SourceAnchor::IrondeepMine),
            "tower banner elevation remains separate from its map marker and mine references");
    double maximum_error = 0.;
    for (unsigned a = 0; a < 17; ++a)
        for (unsigned b = a + 1; b < 17; ++b) {
            const auto first = static_cast<SourceAnchor>(a), second = static_cast<SourceAnchor>(b);
            const auto x = layout.source_xyz(first), y = layout.source_xyz(second);
            const double source_plan = std::hypot(x[0] - y[0], x[1] - y[1]);
            const double ground_distance = space.dist(space.ground(layout.point(space, first)),
                                                      space.ground(layout.point(space, second)));
            maximum_error = std::max(maximum_error, std::abs(ground_distance / source_plan - 1.));
        }
    require(maximum_error < .016, "all source marker pairs retain the measured native H2 fit");
    std::cout << "Source survey: " << terrain.nodes().size() << " terrain nodes; " << native
              << " m H2 between general anchors versus 2103.717 source-plan units; maximum marker error "
              << 100 * maximum_error << "%\n";
}

void source_hall_route(const Catalog &catalog, const Terrain &terrain, std::span<const PropPlacement> props,
                       h3::Vec approach, h3::Vec entry, h3::Vec center, const char *label) {
    World world(catalog, terrain, false, 2, props, false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = terrain.space();
    const auto floor = world.walking_surface(center, center, .58);
    require(floor && space.dist(*floor, center) < .1 &&
                world.acoustic_footing(*floor).object == &world.objects().front(),
            "source hall center rests on its authored floor without terrain bleed");
    const auto threshold = world.walking_surface(entry, entry, .58);
    require(threshold && space.dist(*threshold, entry) < .2 && world.position_clear(*threshold, .58),
            "source hall entry has supported body clearance");
    const auto body = world.spawn("core:swordsman", 0, approach);
    if (!body) {
        const auto coordinates = space.fermi(approach);
        const auto sample = terrain.sample(approach);
        const auto nearest = terrain.nearest(approach);
        std::cerr << label << " hall approach spawn rejected at " << coordinates[0] << ',' << coordinates[1] << ','
                  << coordinates[2] << " walkable=" << sample.walkable
                  << " body_clear=" << world.position_clear(approach, .58)
                  << " approach_component=" << terrain.component(nearest)
                  << " deployment_component=" << terrain.component(world.deployment_node(0))
                  << " nearest_distance=" << space.dist(approach, terrain.nodes()[nearest].point)
                  << " connector_legal=" << terrain.segment_legal(approach, terrain.nodes()[nearest].point) << '\n';
        const auto direction = space.unit(space.log(center, entry));
        for (double distance : {27., 30., 33., 36., 39., 42., 46., 50., 56., 64., 70.}) {
            const auto p = terrain.surface(space.exp(center, direction * distance));
            const auto q = terrain.sample(p);
            std::cerr << "  entry distance " << distance << " height=" << space.height(p)
                      << " walkable=" << q.walkable << " body_clear=" << world.position_clear(p, .58) << '\n';
        }
    }
    require(body && world.possess(body), "source hall approach admits infantry");
    const auto start = world.inspect(body)->position;
    require(space.dist(start, approach) < .5, "source hall route begins at the authored approach");
    for (const auto goal : {*threshold, *floor, *threshold, start}) {
        if (!world.move_to(body, goal)) {
            std::cerr << label << " source hall rejected an entrance route\n";
            for (const auto &failure : world.path_failure_details())
                std::cerr << "  " << failure.reason << '\n';
            throw std::runtime_error("source hall entrance is disconnected");
        }
        for (int tick = 0; tick < 3500 && space.dist(world.inspect(body)->position, goal) > .6; ++tick)
            world.step();
        require(space.dist(world.inspect(body)->position, goal) <= .6 && !world.inspect(body)->airborne,
                "infantry walks into and out of the source hall");
    }
    const auto eye = space.offset(*floor, 0, 1.7, 0);
    require(world.precipitation_blocked(eye, space.height(space.offset(eye, 0, 40., 0))),
            "source hall's roof provides native overhead cover");
    std::cout << label << " source hall: supported floor, cover and two-way entrance passed\n";
}

void source_north_hall(const Catalog &catalog) {
    const SourceNorthSlice fixture(catalog.landscape_content);
    const auto p = fixture.terrain.space().fermi(fixture.hall_center);
    require(std::abs(p[0] + 235.489) < .001 && std::abs(p[1] - 1033.261) < .001 &&
                std::abs(p[2] - 50.621) < .001, "north hall retains the source floor centroid");
    source_hall_route(catalog, fixture.terrain, fixture.props, fixture.approach,
                      fixture.entrance(), fixture.floor(), "Northern");
}

void source_south_hall(const Catalog &catalog) {
    const SourceSouth fixture(catalog.landscape_content);
    const auto p = fixture.terrain.space().fermi(fixture.hall_center);
    require(std::abs(p[0] + 21.564352) < .001 && std::abs(p[1] + 1042.990653) < .001 &&
                std::abs(p[2] - 99.369557) < .001, "south hall retains the source floor centroid");
    source_hall_route(catalog, fixture.terrain, fixture.props, fixture.approach(),
                      fixture.hall_point(0, 0, 38), fixture.hall_center, "Southern");
}

void source_bridge_route(const Catalog &catalog) {
    const SourceBridgeSlice fixture(catalog.landscape_content);
    const auto &terrain = fixture.terrain;
    const auto &space = terrain.space();
    World world(catalog, terrain, false, 4, std::span(fixture.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    require(space.height(fixture.deck(0)) - space.height(terrain.surface(fixture.deck(0))) > 10.,
            "source bridge retains the ravine below its deck");
    for (double z : {-50., -40., -20., 0., 20., 40., 50.}) {
        const auto desired = fixture.deck(z);
        const auto support = world.walking_surface(desired, desired, .58);
        if (!support || space.dist(*support, desired) >= .2 || !world.position_clear(*support, .58) ||
            world.acoustic_footing(*support).object != &world.objects().front()) {
            std::cerr << "North bridge support z=" << z << " present=" << bool(support)
                      << " terrain_delta=" << space.height(terrain.surface(desired)) - space.height(desired);
            if (support)
                std::cerr << " displacement=" << space.dist(*support, desired)
                          << " body_clear=" << world.position_clear(*support, .58)
                          << " footing=" << (world.acoustic_footing(*support).object ?
                                                world.acoustic_footing(*support).object->name : "terrain");
            std::cerr << '\n';
        }
        require(support && space.dist(*support, desired) < .2 && world.position_clear(*support, .58) &&
                    world.acoustic_footing(*support).object == &world.objects().front(),
                "source bridge deck supplies clear native support across its span");
    }
    for (const char *role : {"core:swordsman", "core:catapult"}) {
        const auto start = fixture.approach(-1), finish = fixture.approach(1);
        const auto body = world.spawn(role, 0, start);
        require(body && world.possess(body) && space.dist(world.inspect(body)->position, start) < .5,
                "source bridge approach admits the tested body");
        for (const auto goal : {finish, start}) {
            if (!world.move_to(body, goal)) {
                for (const auto &failure : world.path_failure_details()) std::cerr << failure.reason << '\n';
                throw std::runtime_error(std::string(role) + " source bridge route is disconnected");
            }
            for (int tick = 0; tick < 7000 && space.dist(world.inspect(body)->position, goal) > .8; ++tick)
                world.step();
            require(space.dist(world.inspect(body)->position, goal) <= .8 && !world.inspect(body)->airborne,
                    "tested body crosses the source bridge in both directions");
        }
        world.release();
        require(world.kill(body), "clear source bridge route fixture");
        world.step();
        std::cout << role << " crossed the source bridge both ways\n";
    }
}

void source_tower_routes(const Catalog &catalog, bool check_banners = false) {
    const SourceTowers fixture(catalog.landscape_content);
    const auto &terrain = fixture.terrain;
    const auto &space = terrain.space();
    const auto west = space.fermi(fixture.centers[0]), east = space.fermi(fixture.centers[1]);
    require(east[0] > west[0] && east[1] < west[1], "source east tower is east and south of west tower");
    constexpr std::array source_positions{
        std::array{16.70052, -973.51044, 92.35382}, std::array{66.77279, -978.48701, 92.06971},
        std::array{12.38216, -248.18427, 53.21128}, std::array{113.25130, -444.04365, 69.09747}};
    for (std::size_t i = 0; i < source_positions.size(); ++i) {
        const auto p = space.fermi(fixture.centers[i]);
        for (std::size_t axis = 0; axis < 3; ++axis)
            require(std::abs(p[axis] - source_positions[i][axis]) < .001,
                    "each tower retains its measured TBC WMO pivot");
    }
    World world(catalog, terrain, false, 4, std::span(fixture.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const SourceBanners banners(catalog.landscape_content);
    constexpr std::array banner_ids{SourceAnchor::WestFrostwolfTower, SourceAnchor::EastFrostwolfTower,
                                    SourceAnchor::IcebloodTower, SourceAnchor::TowerPoint};
    for (std::size_t i = 0; i < fixture.centers.size(); ++i) {
        const auto start = fixture.approach(i);
        const auto desired = fixture.local(i, 6., 21.8, 8.);
        const auto top = world.walking_surface(desired, desired, .58);
        require(top && space.dist(*top, desired) < .2 && world.position_clear(*top, .58) &&
                    world.acoustic_footing(*top).object == &world.objects()[i],
                "source tower upper lookout has supported body clearance");
        const auto body = world.spawn("core:swordsman", 0, start);
        require(body && world.possess(body) && space.dist(world.inspect(body)->position, start) < .5,
                "source tower approach admits infantry");
        std::vector<h3::Vec> goals{*top};
        if (check_banners) {
            const auto banner = banners.get(space, banner_ids[i]);
            require(banner.has_value(), "source tower banner anchor exists");
            const auto support = world.walking_surface(banner->point, banner->point, .58);
            require(support && space.dist(*support, banner->point) < .35 && world.position_clear(*support, .58) &&
                        world.acoustic_footing(*support).object == &world.objects()[i],
                    "source tower banner has clear upper-floor support at its reconstructed position");
            constexpr std::array upper_walls{
                std::array{-6., -2.45}, std::array{-6., 0.}, std::array{-6., 2.45},
                std::array{-5.1, -4.025}, std::array{-3., -5.25}, std::array{-.9, -6.475},
                std::array{.9, -6.475}, std::array{3., -5.25}, std::array{5.1, -4.025}};
            for (const auto &[x, z] : upper_walls)
                require(!world.position_clear(fixture.local(i, x, 21.85, z), .3),
                        "the visible upper tower wall has matching collision");
            require(!world.visible_at(space.offset(*support, 0, 1., 0), space.offset(*support, 0, 16., 0)),
                    "the tower roof covers its reconstructed banner floor");
            goals.push_back(*support);
            goals.push_back(*top);
        }
        goals.push_back(start);
        std::size_t goal_index = 0;
        for (const auto goal : goals) {
            if (!world.move_to(body, goal)) {
                std::cerr << fixture.props[i].name << " rejected goal " << goal_index << '\n';
                for (const auto &failure : world.path_failure_details()) std::cerr << failure.reason << '\n';
                throw std::runtime_error("source tower stairs are disconnected");
            }
            int tick = 0;
            for (; tick < 7000 && space.dist(world.inspect(body)->position, goal) > .6; ++tick)
                world.step();
            if (space.dist(world.inspect(body)->position, goal) > .6 || world.inspect(body)->airborne) {
                const auto *actor = world.inspect(body);
                const auto offset = space.log(fixture.centers[i], actor->position);
                const auto axes = space.frame(fixture.centers[i], fixture.yaws[i]);
                std::cerr << fixture.props[i].name << " goal " << goal_index << " stopped after " << tick
                          << " ticks, remaining=" << space.dist(actor->position, goal)
                          << " airborne=" << actor->airborne << " local=" << space.dot(offset, axes.east)
                          << ',' << space.dot(offset, axes.up) << ',' << space.dot(offset, axes.north)
                          << " moving=" << actor->moving << " route=" << actor->waypoint << '/'
                          << actor->route.size() << " path_failed=" << actor->path_failed
                          << " stair_stall=" << actor->stair_stall << '\n';
            }
            require(space.dist(world.inspect(body)->position, goal) <= .6 && !world.inspect(body)->airborne,
                    "infantry climbs and descends the source tower");
            ++goal_index;
        }
        world.release();
        require(world.kill(body), "clear source tower route fixture");
        world.step();
        std::cout << fixture.props[i].name << " stairs and lookout passed\n";
    }
}

void back_passages(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 12, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    const double radius = catalog.units.at("core:swordsman").radius;
    const auto pool = space.from_fermi(mirror_tarn[0], mirror_tarn[1]);
    require(terrain.sample(pool).water && !terrain.legal(pool), "the tarn has water below its dry shore trail");
    for (const auto &passage : passages()) {
        const auto check = [&](bool condition, std::string_view reason) {
            if (!condition)
                throw std::runtime_error(std::string(passage.name) + ": " + std::string(reason));
        };
        const auto metrics = field.measure_passage(passage);
        const double start = passage.knots.front().north, end = passage.knots.back().north;
        std::cout << passage.name << ": " << metrics.distance << " m, " << 100 * metrics.max_grade
                  << "% maximum grade, " << metrics.road_separation << " m across from the road\n";
        check(metrics.distance > 140 && metrics.road_separation > 50 && metrics.max_grade < .45 && metrics.walkable,
              "the cut should form a separate walkable route on gentle grades");
        check(space.dist(field.passage_point(passage, start), field.road_point(start)) < .05 &&
                  space.dist(field.passage_point(passage, end), field.road_point(end)) < .05,
              "both approaches must join the existing road");
        const int component = terrain.component(terrain.nearest(field.road_point(start)));
        auto previous = field.passage_point(passage, start);
        const int panels = static_cast<int>(std::ceil((end - start) * 2.));
        for (int i = 1; i <= panels; ++i) {
            const double north = std::lerp(start, end, static_cast<double>(i) / panels);
            const auto point = field.passage_point(passage, north);
            const auto support = world.walking_surface(point, previous, radius);
            if (!support || space.dist(*support, point) > .08 || !world.position_clear(point, radius))
                check(false, "infantry clearance at north " + std::to_string(north));
            if (i % 16 == 0) {
                const int node = terrain.nearest(point, component);
                if (node < 0 || space.dist(terrain.nodes()[node].point, point) > 8.)
                    check(false, "no nearby connected terrain node at north " + std::to_string(north));
            }
            previous = point;
        }
        const bool covered = passage.landmark == Landmark::FrostglassGrotto || passage.landmark == Landmark::Watergate ||
                             passage.landmark == Landmark::Postern;
        if (!covered)
            continue;
        const auto middle = field.passage_point(passage, passage.station);
        const auto eye = space.offset(middle, 0, 1.65, 0);
        check(world.precipitation_blocked(eye, space.height(eye) + 9), "overhead cover must be solid");
        const auto entry = field.passage_point(passage, passage.station - 13);
        const auto exit = field.passage_point(passage, passage.station + 13);
        const auto body = world.spawn("core:swordsman", 0, entry);
        check(body && world.possess(body), "a field unit must be able to enter the passage");
        for (const auto target : {exit, entry}) {
            for (int tick = 0; tick < 400; ++tick) {
                const auto *actor = world.inspect(body);
                check(actor && !actor->airborne, "passage traversal lost its footing");
                if (space.dist(actor->position, target) < .2)
                    break;
                const auto base = space.ground(actor->position);
                const auto heading = space.unit(space.log(base, space.ground(target)));
                const auto frame = space.frame(base);
                const double east = space.dot(heading, frame.east), north = space.dot(heading, frame.north);
                world.player_intent({.east = east, .north = north, .facing_yaw = std::atan2(east, north), .facing = true});
                world.step();
            }
            check(space.dist(world.inspect(body)->position, target) < .2, "possessed infantry must reach the far end");
        }
        world.kill(body);
        world.step();
    }
    // Witness from a longer match. A wayshrine at the first bend could leave
    // a clear goal with no connection around its foundation.
    const auto approach = [&](double east, double north) { return terrain.surface(space.from_fermi(east, north)); };
    const auto scout = world.spawn("core:swordsman", 0, approach(-69.453, 94.223));
    require(scout && world.possess(scout) && world.move_to(scout, approach(-70.383, 98.947)),
            "the northern approach stays connected beside the wayshrine");
}

void frostbrook_crossings(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 12, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &h = field.terrain.space();
    unsigned bridges = 0;
    for (const auto &bridge : world.objects()) {
        if (bridge.base != "valley:bridge_deck")
            continue;
        ++bridges;
        require(field.terrain.sample(bridge.position).water && !field.terrain.legal(bridge.position),
                "Frostbrook flows below the raised deck");
        for (const double lane : {-1.6, 0., 1.6}) {
            const auto *unit = lane == 0 ? "core:catapult" : "core:swordsman";
            const auto at = [&](double end) {
                return field.terrain.surface(h.offset(bridge.position, lane, 0, end * 7.2, bridge.yaw));
            };
            const auto body = world.spawn(unit, 0, at(-1));
            require(body && world.possess(body), "crossing witness spawns in the approach lane");
            for (const double direction : {1., -1.}) {
                const auto start = at(-direction), goal = at(direction);
                require(world.teleport(body, start), "crossing approach has clear native footing");
                unsigned deck_steps = 0;
                for (int tick = 0; tick < 400; ++tick) {
                    const auto *actor = world.inspect(body);
                    require(actor && !actor->airborne, "crossing remains grounded across both deck seams");
                    if (h.dist(actor->position, goal) <= .16)
                        break;
                    const auto before = actor->position;
                    const auto ground = h.ground(before);
                    const auto heading = h.unit(h.log(ground, h.ground(goal)));
                    const auto frame = h.frame(ground);
                    const double east = h.dot(heading, frame.east), north = h.dot(heading, frame.north);
                    world.player_intent({.east = east, .north = north, .facing_yaw = std::atan2(east, north),
                                         .facing = true});
                    const double budget = actor->values.effective(Value::MoveSpeed) * limits::step;
                    world.step();
                    const auto *moved = world.inspect(body);
                    require(moved && h.dist(before, moved->position) <= budget + .001,
                            "bridge transitions fit the native movement budget");
                    const auto support = world.acoustic_footing(moved->position);
                    deck_steps += support.object == &bridge && support.material == AcousticMaterial::Bridge &&
                                  field.terrain.sample(moved->position).water;
                }
                require(h.dist(world.inspect(body)->position, goal) <= .16 && deck_steps > 15,
                        "infantry and siege reach the opposite bank over the actual bridge");
                std::cout << "Frostbrook crossing " << bridges << ", lane " << lane << ", direction "
                          << direction << ": " << deck_steps << " ticks on the deck above water\n";
            }
            world.kill(body);
            world.step();
        }
    }
    require(bridges == 2, "both Frostbrook bridges have native crossing coverage");
}

void steer_toward(World &world, Handle actor, h3::Vec goal) {
    const auto &space = world.terrain().space();
    const auto base = space.ground(world.inspect(actor)->position);
    const auto tangent = space.unit(space.log(base, space.ground(goal)));
    const auto axes = space.frame(base);
    const double east = space.dot(tangent, axes.east), north = space.dot(tangent, axes.north);
    world.player_intent({.east = east, .north = north, .facing_yaw = std::atan2(east, north), .facing = true});
}

void walk_toward(World &world, Handle actor, h3::Vec goal) {
    steer_toward(world, actor, goal);
    world.step();
}

void frostbrook_wading(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 4, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    for (const double east : frostbrook_fords) {
        const auto at = [&](double north) {
            return terrain.surface(space.from_fermi(frostbrook_ford_east(east, north), north));
        };
        double grade = 0, deepest = 0;
        auto previous = at(-15.5);
        for (int i = 1; i <= 155; ++i) {
            const double north = -15.5 + i * .2;
            const auto point = at(north);
            grade = std::max(grade, std::abs(space.height(point) - space.height(previous)) /
                                    space.dist(space.ground(previous), space.ground(point)));
            deepest = std::max(deepest, terrain.water_level() - space.height(point));
            if (!terrain.legal(point))
                throw std::runtime_error("Frostbrook ford lacks native support at east " + std::to_string(east) +
                                         ", north " + std::to_string(north) +
                                         ", height " + std::to_string(space.height(point)));
            previous = point;
        }
        require(grade < .80 && deepest > .15 && deepest < .46, "the ford has a graded bank and actual shallow water");
        const auto actor = world.spawn("core:swordsman", 0, at(-15.5));
        require(actor && world.possess(actor), "infantry can start at the dry ford approach");
        for (const double direction : {1., -1.}) {
            if (!world.teleport(actor, at(-15.5 * direction)))
                throw std::runtime_error("Frostbrook ford approach blocked at east " + std::to_string(east) +
                                         ", direction " + std::to_string(direction));
            const auto goal = at(15.5 * direction);
            int wet_steps = 0;
            for (int tick = 0; tick < 450; ++tick) {
                const auto *body = world.inspect(actor);
                require(body && !body->airborne, "the ford keeps the actor grounded");
                if (space.dist(body->position, goal) < .18)
                    break;
                const double north = space.fermi(body->position)[1];
                walk_toward(world, actor, at(std::clamp(north + direction * .65, -15.5, 15.5)));
                const auto moved = world.inspect(actor)->position;
                if (space.height(moved) < terrain.water_level() - .05 &&
                    world.acoustic_footing(moved).material == AcousticMaterial::Water)
                    ++wet_steps;
            }
            if (space.dist(world.inspect(actor)->position, goal) >= .18 || wet_steps <= 12) {
                const auto [x, z, height] = space.fermi(world.inspect(actor)->position);
                throw std::runtime_error("Frostbrook ford failed to cross from direction " + std::to_string(direction) +
                                         " at east " + std::to_string(x) + ", north " + std::to_string(z) +
                                         ", height " + std::to_string(height) + ", wet steps " + std::to_string(wet_steps));
            }
            std::cout << "Frostbrook ford at " << east << ", direction " << direction << ": " << wet_steps
                      << " wading ticks, " << deepest << " m depth, " << 100 * grade << "% maximum grade\n";
        }
        world.kill(actor);
        world.step();
    }
}

void frostbrook_causeway(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    for (int east = -61; east <= 61; ++east) {
        const auto bed = space.from_fermi(east, frostbrook_channel_north(east));
        if (terrain.height(bed) >= terrain.water_level() - .03)
            throw std::runtime_error("Frostbrook has a dry gap at east " + std::to_string(east));
    }
    const auto causeway = std::ranges::find(world.objects(), std::string_view("valley:frostbrook_culvert"),
                                          &WorldObject::base);
    require(causeway != world.objects().end() && terrain.sample(causeway->position).water &&
                !terrain.legal(causeway->position),
            "water runs below the central stone causeway");
    const auto at = [&](double end) { return field.road_point(frostbrook_culvert_north + end * 5.2); };
    const auto siege = world.spawn("core:catapult", 0, at(-1.));
    require(siege && world.possess(siege), "siege can enter the stone causeway");
    for (const double direction : {1., -1.}) {
        require(world.teleport(siege, at(-direction)), "both causeway approaches support siege");
        const auto goal = at(direction);
        int steps_over_water = 0;
        for (int tick = 0; tick < 340; ++tick) {
            const auto *actor = world.inspect(siege);
            require(actor && !actor->airborne, "siege remains on native footing across the culvert seams");
            if (space.dist(actor->position, goal) < .17)
                break;
            walk_toward(world, siege, goal);
            const auto foot = world.inspect(siege)->position;
            steps_over_water += terrain.sample(foot).water && world.acoustic_footing(foot).object == &*causeway;
        }
        require(space.dist(world.inspect(siege)->position, goal) < .17 && steps_over_water > 10,
                "siege reaches both banks over the actual stone span");
        std::cout << "Frostbrook stone causeway, direction " << direction << ": " << steps_over_water
                  << " siege ticks on the deck above water\n";
    }
}

void siege_routes(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &h = field.terrain.space();
    // Positions from a full battle where the mine road and keep approach
    // were reported disconnected for the widest field unit.
    for (const auto &[x, z, goal_x, goal_z] : {std::array{10.19, 10.56, 31.37, 12.85},
                                               std::array{0.9, 80.2, 0.9, 93.0}}) {
        const auto body = world.spawn("core:catapult", 0, field.point(x, z));
        const auto goal = field.point(goal_x, goal_z);
        if (!body || !world.possess(body) || !world.move_to(body, goal))
            throw std::runtime_error("catapult approach from station " + std::to_string(z) +
                                     " to " + std::to_string(goal_z) + " could not be planned");
        for (int tick = 0; tick < 1800; ++tick) {
            const auto *actor = world.inspect(body);
            require(actor != nullptr, "the catapult stays alive along the approach");
            if (h.dist(actor->position, goal) <= .4)
                break;
            world.step();
        }
        const auto *actor = world.inspect(body);
        require(actor && h.dist(actor->position, goal) <= .4, "catapult reaches its exact approach by moving");
        world.kill(body);
        world.step();
    }
}

void bridge_retreat(const Catalog &catalog, const Battlefield &field, bool diagnose = false,
                    bool native_controls = false) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    if (native_controls) world.set_actor_control_source({});
    world.reinforce_rate = 0;
    world.set_relation(0, 1, -1, true);
    const auto &h = field.terrain.space();
    // A live match put a catapult inside its minimum range on this deck.
    const auto deck_column = h.from_fermi(15.1772282283, 1.3666783181, 3.94);
    const auto deck_support = world.walking_surface(deck_column, deck_column, catalog.units.at("core:catapult").radius);
    require(deck_support && world.acoustic_footing(*deck_support).material == AcousticMaterial::Bridge,
            "the siege fixture uses the bridge's native support at this curvature");
    const auto on_deck = *deck_support;
    const auto engine = world.spawn("core:catapult", 1, on_deck);
    const auto enemy = world.spawn("core:oathkeeper", 0, field.point(16.08, 5.65));
    require(engine && enemy && world.teleport(engine, on_deck) && world.set_ai(enemy, false) &&
                world.set_tactical_order(engine, field.point(13.575, 8.3), 0., 6.5),
            "the siege engine starts on the deck with an enemy at the far approach");
    const auto report = [&](int tick) {
        const auto *actor = world.inspect(engine);
        const auto *opponent = world.inspect(enemy);
        if (!actor || !opponent) {
            std::cout << "Retreat probe tick " << tick << ": actor=" << bool(actor)
                      << " enemy=" << bool(opponent) << '\n';
            return;
        }
        const auto [ax, az, ay] = h.fermi(actor->position);
        const auto [bx, bz, by] = h.fermi(opponent->position);
        const auto [gx, gz, gy] = h.fermi(actor->move_goal);
        const auto &attack = catalog.attacks.at(catalog.units.at(actor->base).attack);
        std::cout << "Retreat probe tick " << tick << ": engine=" << ax << ',' << az << ',' << ay
                  << " enemy=" << bx << ',' << bz << ',' << by
                  << " distance=" << h.dist(actor->position, opponent->position)
                  << " ground-distance=" << h.dist(h.ground(actor->position), h.ground(opponent->position))
                  << " minimum=" << attack.minimum_range
                  << " visible=" << world.visible_at(h.offset(actor->position, 0, 1.55, 0),
                                                     h.offset(opponent->position, 0, 1.23, 0))
                  << " target=" << actor->target.ref << " ai=" << actor->ai
                  << " controller=" << static_cast<int>(actor->controller)
                  << " weapon=" << static_cast<int>(actor->weapon.phase)
                  << " moving=" << actor->moving << " airborne=" << actor->airborne
                  << " stepping=" << actor->step_target.has_value()
                  << " move-goal=" << gx << ',' << gz << ',' << gy
                  << " queued=" << actor->route_queued << '/' << actor->queued_goal.has_value()
                  << " awaiting=" << actor->awaiting_route << " path-at=" << actor->path_at
                  << " learner=" << bool(world.combat_ai_controller())
                  << " scripted=" << world.externally_controlled(engine)
                  << " path-request=" << actor->path_request.has_value()
                  << " path-failures=" << world.stats().path_failures << '\n';
    };
    const auto *initial_engine = world.inspect(engine);
    const auto *initial_enemy = world.inspect(enemy);
    const auto &attack = catalog.attacks.at(catalog.units.at(initial_engine->base).attack);
    require(h.dist(h.ground(initial_engine->position), h.ground(initial_enemy->position)) < attack.minimum_range &&
                world.visible_at(h.offset(initial_engine->position, 0, 1.55, 0),
                                 h.offset(initial_enemy->position, 0, 1.23, 0)),
            "the siege fixture has a visible enemy inside minimum range");
    if (diagnose) report(0);
    std::optional<h3::Vec> retreat;
    int elapsed = 0;
    for (int tick = 0; tick < 100; ++tick) {
        world.step();
        elapsed = tick + 1;
        const auto *actor = world.inspect(engine);
        require(actor && !actor->airborne, "the retreat remains on native footing");
        if (diagnose && (tick < 20 || tick % 10 == 9)) report(tick + 1);
        // Scripted local controls can produce a supported move_goal directly;
        // native squad controls publish path_request. Both still pass through
        // the same movement and footing checks below.
        const auto goal = actor->path_request ? actor->path_request :
                          (actor->moving && actor->target == enemy ? std::optional{actor->move_goal} : std::nullopt);
        if (goal && (!retreat || h.fermi(*goal)[1] < h.fermi(*retreat)[1])) {
            retreat = goal;
            const auto [east, north, height] = h.fermi(*retreat);
            if (diagnose)
                std::cout << "Siege retreat targets " << east << ", " << north << ", " << height
                          << " from a deck height of " << h.height(on_deck) << '\n';
        }
        if (h.fermi(actor->position)[1] < -1.)
            break;
    }
    if (!retreat) report(elapsed);
    require(retreat.has_value(), "the siege engine targets a retreat inside its minimum range");
    if (native_controls)
        require(world.inspect(engine)->path_request.has_value(), "native siege controls publish a retreat route");
    const auto support = world.walking_surface(*retreat, on_deck, catalog.units.at("core:catapult").radius);
    require(support && h.dist(*retreat, *support) < .05 &&
                world.acoustic_footing(*support).material == AcousticMaterial::Bridge && h.fermi(*support)[1] < -3.9,
            "a close-range siege retreat targets the supported bridge deck");
    require(h.fermi(world.inspect(engine)->position)[1] < -1. && world.stats().path_failures == 0,
            "the siege engine backs across the bridge without a disconnected route");
}

void frostbrook_tower_entries(const Catalog &catalog, const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &h = terrain.space();
    World world(catalog, terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    for (int team = 0; team < team_count; ++team) {
        const auto &site = field.sites[field.strongholds[team].towers.front()];
        const auto &tower = world.objects()[site.tower];
        const auto &entry = catalog.visuals.at(tower.base).outpost.value().entrance;
        const auto door = h.offset(tower.position, entry[0] * tower.scale, entry[1] * tower.scale,
                                   entry[2] * tower.scale, tower.yaw);
        const auto threshold = world.walking_surface(door, door, .58);
        require(threshold && !terrain.sample(*threshold).water, "the watchtower threshold has dry native footing");

        const double side = team == 0 ? 1. : -1.;
        const auto approach = field.road_point(side * 8., -side * frostbrook_bridge_east);
        const auto inside = h.offset(tower.position, -3.55 * tower.scale, 0, 0, tower.yaw);
        const auto body = world.spawn("core:swordsman", team, approach);
        require(body && world.possess(body), "the watchtower approach admits infantry");
        const auto outside = world.inspect(body)->position;
        require(h.dist(outside, approach) < .5, "infantry can start on the bridge approach");
        for (const auto goal : {inside, outside}) {
            require(world.move_to(body, goal), "the watchtower doorway connects to the native route graph");
            for (int tick = 0; tick < 850 && h.dist(world.inspect(body)->position, goal) > .5; ++tick)
                world.step();
            if (h.dist(world.inspect(body)->position, goal) > .5)
                throw std::runtime_error(site.name + " infantry could not walk from the bridge through the doorway and back");
        }
        std::cout << site.name << " entrance connected in both directions\n";
    }
    require(world.stats().path_failures == 0, "Frostbrook tower approaches reject no routes");
}

void bunker_roofs(const Catalog &catalog, const Battlefield &field) {
    const auto &h = field.terrain.space();
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    unsigned bunkers = 0;
    for (const auto &bunker : world.objects()) {
        if (bunker.base != "valley:bunker")
            continue;
        ++bunkers;
        const auto local = [&](double x, double y, double z) {
            return h.offset(bunker.position, x * bunker.scale, y * bunker.scale, z * bunker.scale, bunker.yaw);
        };
        const auto &ramp = bunker.walk_surfaces.front();
        const auto height = [&](double z) {
            return (ramp.center[1] + ramp.rise_z * (z * bunker.scale - ramp.center[2])) / bunker.scale;
        };
        for (double z = -4.; z < 4.; z += .15)
            for (double x : {-4.59, 4.59})
                require(object_overlap(bunker, h, local(x, 2.81, z), .01, .02),
                        "bunker parapet is continuous and seated on the roof slab");
        for (double z : {6.1, 7.4, 8.6})
            for (double x : {2.484, 4.278})
                require(object_body_overlap(bunker, h, local(x, height(z), z), .14, 1.9),
                        "bunker stair guard has continuous native collision");
        const double foot = (ramp.center[2] + ramp.half[2]) / bunker.scale;
        // The hill can cover the lowest treads. Stage at the first usable
        // approach surface at the foot of the staircase.
        std::optional<h3::Vec> start;
        for (const double offset : {.75, .36, .05, -.29, -.65, -1., -1.35}) {
            const auto desired = local(3.38, height(std::min(foot, foot + offset)), foot + offset);
            const auto ground = field.terrain.surface(desired);
            const auto top = h.height(ground) > h.height(desired) ? ground : desired;
            const auto point = world.walking_surface(top, top, .58);
            if (point && field.terrain.body_clear(*point, 1.9) && world.position_clear(*point, .58)) {
                start = point;
                break;
            }
        }
        if (!start) {
            const auto candidate = field.terrain.surface(local(3.38, 0, foot + .36));
            std::cerr << bunker.name << " approach terrain legal " << field.terrain.legal(candidate) << '\n';
            for (const auto &other : world.objects())
                if (other.enabled && object_body_overlap(other, h, h.offset(candidate, 0, .33, 0), .58, 1.57))
                    std::cerr << "approach intersects " << other.name << " " << other.base << '\n';
        }
        require(start.has_value(), (bunker.name + " has reachable footing at the stair approach").c_str());
        const auto roof = local(3.38, 2.73, 3.11);
        const auto body = world.spawn("core:swordsman", 0, *start);
        require(body && world.teleport(body, *start) && world.possess(body),
                (bunker.name + " has a clear stair approach").c_str());
        for (const auto goal : {roof, *start}) {
            require(world.move_to(body, goal),
                    (bunker.name + " connects the stair approach and roof").c_str());
            for (int tick = 0; tick < 510 && h.dist(world.inspect(body)->position, goal) > .35; ++tick)
                world.step();
            require(h.dist(world.inspect(body)->position, goal) <= .35 && !world.inspect(body)->airborne,
                    (bunker.name + " infantry reaches the roof and descends without falling").c_str());
        }
        const auto tread = local(3.38, height(8.36), 8.36);
        require(world.teleport(body, tread) && world.jump(body), "infantry can jump on the bunker stairs");
        for (int tick = 0; tick < 70 && world.inspect(body)->airborne; ++tick)
            world.step();
        require(!world.inspect(body)->airborne && h.dist(world.inspect(body)->position, tread) < .035,
                "infantry finds the same bunker tread after jumping");
        world.release();
        require(world.kill(body), "clear the bunker route fixture");
        std::cout << bunker.name << " roof route and stair jump passed\n";
    }
    require(bunkers > 0, "the valley has bunkers to audit");
}

void frostbrook_objective_separation(const Catalog &catalog, const Battlefield &field) {
    const Match match(catalog, field);
    const auto &world = match.world();
    const auto &space = field.terrain.space();
    const auto middle = field.sites[field.middle].flag;
    const auto &bow = catalog.attacks.at(catalog.units.at("core:archer").attack);
    for (const auto &home : field.strongholds) {
        const auto yard_index = home.graveyards.front();
        const auto yard = field.sites[yard_index].flag;
        const auto tower = home.towers.front();
        const auto flag = field.sites[tower].flag;
        require(space.dist(middle, yard) > 2 * flag_reach + bow.range &&
                    space.dist(yard, flag) > 2 * flag_reach + bow.range,
                "the forward graveyard has a separate fight outside field bow range");
        for (const auto &guard : std::span(match.sites()[tower].guards).first(3)) {
            const auto *actor = world.inspect(guard.body);
            require(actor && actor->tactical_order, "the outwork has all three of its posted defenders");
            const auto &order = *actor->tactical_order;
            const auto &attack = catalog.attacks.at(catalog.units.at(actor->base).attack);
            const double reach = order.hold_position ? attack.reach(actor->values) : order.leash + attack.range;
            require(space.dist(order.destination, middle) > reach + flag_reach &&
                        space.dist(order.destination, yard) > reach + flag_reach,
                    "an outwork defender can engage inside a neighboring graveyard's capture footprint");
        }
        for (const auto &guard : match.sites()[yard_index].guards) {
            const auto *actor = world.inspect(guard.body);
            require(actor && actor->tactical_order, "the forward graveyard has all four of its posted defenders");
            const auto &order = *actor->tactical_order;
            require(space.dist(order.destination, middle) > order.leash + flag_reach &&
                        space.dist(order.destination, flag) > order.leash + flag_reach,
                    "a forward graveyard guard can chase into a neighboring capture footprint");
        }
    }
}

void building_entries(const Catalog &catalog, const Battlefield &field) {
    const World world(catalog, field.terrain, false, 12, std::span(field.props), false);
    const auto &h = field.terrain.space();
    unsigned entries = 0, memorials = 0;
    for (const auto &building : world.objects()) {
        const bool mine = building.base == "valley:mine", gallery = building.base == "valley:mine_gallery";
        const bool gate = building.base == "valley:gatehouse";
        const bool lodge = building.name == "Crossing keeper's lodge", chapel = building.name == "Frostbrook chapel";
        const bool memorial = building.base == "valley:grave_arch";
        if (!mine && !gallery && !gate && !lodge && !chapel && !memorial)
            continue;
        const auto axes = object_frame(building, h);
        const auto local = [&](double x, double y, double z) {
            return h.exp(building.position, (axes.east * x + axes.up * y + axes.north * z) * building.scale);
        };
        if (memorial) {
            for (const double side : {-1., 1.}) {
                const auto eave = local(0, 1.65, side * .82), above = local(0, 4.8, side * .82);
                const auto outside = local(0, 1.65, side * 1.16), outside_above = local(0, 4.8, side * 1.16);
                require(!world.visible_at(eave, above) && world.precipitation_blocked(eave, h.height(above)),
                        "the memorial eave supplies overhead cover beyond the lintel");
                require(world.visible_at(outside, outside_above) &&
                            !world.precipitation_blocked(outside, h.height(outside_above)),
                        "memorial cover ends at the visible roof edge");
            }
            ++memorials;
            continue;
        }
        ++entries;
        // The gallery bends after its entry; its complete floor route is checked below.
        if (gallery)
            continue;
        if (lodge || chapel) {
            const auto footing = std::find_if(building.colliders.begin(), building.colliders.end(),
                [](const Collider &collider) { return collider.center[1] < 0 && collider.half[0] > 3; });
            require(footing != building.colliders.end(), "building has a solid foundation");
            for (double x : {-footing->half[0], footing->half[0]})
                for (double z : {-footing->half[2], footing->half[2]}) {
                    const auto bottom = h.exp(building.position, axes.east * (footing->center[0] + x) +
                        axes.up * (footing->center[1] - footing->half[1]) + axes.north * (footing->center[2] + z));
                    require(field.terrain.height(bottom) - h.height(bottom) > .14,
                            "each foundation corner is embedded in the Frostbrook bank");
                }
        }
        const double x = mine ? -1.15 : 0.;
        const double first = gate ? 5.4 : 8.2;
        const double last = gate ? -5.4 : mine ? -4.8 : 2.2;
        auto previous = field.terrain.surface(local(x, 0, first));
        for (int i = 1; i <= 140; ++i) {
            const double z = std::lerp(first, last, i / 140.);
            const auto desired = local(x, 0, z);
            const auto support = world.walking_surface(desired, previous, .58);
            if (!support)
                throw std::runtime_error(building.name + " entrance blocked at local z " + std::to_string(z));
            previous = *support;
        }
        if (!gate)
            require(world.acoustic_footing(previous).object == &building,
                    "entry trace finishes on the authored floor");
        std::cout << building.name << " entrance verified over " << first - last << " metres\n";
    }
    require(entries >= 6, "both mines and gates and the two Frostbrook buildings have entry coverage");
    require(memorials == std::count_if(field.sites.begin(), field.sites.end(),
                                     [](const Site &site) { return site.kind == SiteKind::Graveyard; }),
            "each graveyard has native cover from its memorial roof");
}

// Exercise the placed structures through the same actor and navigation owners as play.
void authored_structure_routes(const Catalog &catalog, const Battlefield &field, std::string_view filter = {}) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &h = field.terrain.space();
    unsigned towers = 0, halls = 0, galleries = 0;
    for (const auto &building : world.objects()) {
        const bool tower = building.base == "valley:southern_tower";
        const bool hall = building.base == "valley:southern_hall";
        const bool gallery = building.base == "valley:mine_gallery";
        if (!tower && !hall && !gallery)
            continue;
        if (!filter.empty() && building.name != filter)
            continue;
        towers += tower; halls += hall; galleries += gallery;
        const auto local = [&](const std::array<double, 3> &p) {
            return h.offset(building.position, p[0] * building.scale, p[1] * building.scale,
                            p[2] * building.scale, building.yaw);
        };
        std::vector<std::array<double, 3>> route;
        if (tower)
            route = {{6.2, 0, 5.0}, {6.2, 1.8, .6}, {6.2, 3.6, -3.0},
                     {0, 3.6, -3.4}, {-6.2, 3.6, -3.0}, {-6.2, 5.4, .6},
                     {-6.2, 7.2, 4.2}, {-3.2, 7.2, 3.75}};
        else if (hall)
            route = {{0, 0, 9}, {0, 0, 6}, {0, 0, 0}};
        else
            route = {{0, .05, 7.5}, {0, .05, 4}, {0, .05, 0}, {0, .05, -4},
                     {0, .05, -7.5}, {0, .05, -10}, {3.5, .05, -11},
                     {4.6, .05, -13.2}, {4.6, .05, -16}, {4.6, .05, -19.5}};
        std::vector<h3::Vec> points;
        for (std::size_t index = 0; index < route.size(); ++index) {
            const auto &p = route[index];
            const auto desired = local(p);
            const auto support = world.walking_surface(desired, desired, .58);
            if (!support || h.dist(*support, desired) >= .6 ||
                !field.terrain.body_clear(*support, 1.9) || !world.position_clear(*support, .58)) {
                std::cerr << building.name << " blocked route waypoint " << index << " local "
                          << p[0] << "," << p[1] << "," << p[2] << "; support=" << bool(support);
                if (support) {
                    std::cerr << " displacement=" << h.dist(*support, desired)
                              << " terrain_clear=" << field.terrain.body_clear(*support, 1.9)
                              << " objects_clear=" << world.position_clear(*support, .58);
                    for (const auto &other : world.objects())
                        if (other.enabled && object_body_overlap(other, h, h.offset(*support, 0, .33, 0), .58, 1.57))
                            std::cerr << " intersects=" << other.name;
                } else {
                    const auto ground = field.terrain.surface(desired);
                    std::cerr << " ground_offset=" << h.height(ground) - h.height(desired)
                              << " terrain_legal=" << field.terrain.legal(ground)
                              << " ground_clear=" << world.position_clear(ground, .58);
                    for (const auto &other : world.objects())
                        if (other.enabled && object_body_overlap(other, h, h.offset(ground, 0, .33, 0), .58, 1.57))
                            std::cerr << " intersects=" << other.name;
                }
                std::cerr << '\n';
                throw std::runtime_error(building.name + " route lacks native support or body clearance");
            }
            if ((gallery && index >= 2) || (hall && index >= 1))
                require(world.acoustic_footing(*support).object == &building,
                        (building.name + " interior route uses its authored floor").c_str());
            points.push_back(*support);
        }
        const auto body = world.spawn("core:swordsman", 0, points.front());
        require(body && world.teleport(body, points.front()) && world.possess(body),
                (building.name + " route admits infantry").c_str());
        const auto travel = [&](h3::Vec goal, std::size_t index, bool reverse) {
            if (!world.move_to(body, goal)) {
                std::cerr << building.name << " rejected " << (reverse ? "return" : "outbound")
                          << " route to waypoint " << index << "; distance="
                          << h.dist(world.inspect(body)->position, goal) << '\n';
                for (const auto &failure : world.path_failure_details())
                    std::cerr << "  " << failure.reason << "; graph=" << failure.search.graph_nodes
                              << " reached=" << failure.search.reached_nodes
                              << " starts=" << failure.search.starts.size()
                              << " finishes=" << failure.search.finishes.size() << '\n';
                throw std::runtime_error(building.name + " route is not connected");
            }
            for (int tick = 0; tick < 1000 && h.dist(world.inspect(body)->position, goal) > .5; ++tick)
                world.step();
            require(h.dist(world.inspect(body)->position, goal) <= .5 && !world.inspect(body)->airborne,
                    (building.name + " infantry reaches the route waypoint").c_str());
        };
        for (std::size_t i = 1; i < points.size(); ++i)
            travel(points[i], i, false);
        for (std::size_t i = points.size() - 1; i-- > 0;)
            travel(points[i], i, true);
        world.release();
        require(world.kill(body), "clear authored structure route fixture");
        world.step();
    }
    require(filter.empty() ? towers && halls && galleries : towers + halls + galleries == 1,
            "requested authored structures are placed and tested");
}

void mine_approach_routes(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.reinforce_rate = 0;
    world.ai = world.combat = false;
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const auto &mine = mine_terraces[team];
        const auto road = field.road_point(mine.north);
        const auto flag = field.sites[field.strongholds[team].mine].flag;
        const auto body = world.spawn("core:swordsman", team, road);
        require(body && world.possess(body), "mine access road admits infantry");
        for (const auto goal : {flag, road}) {
            require(world.move_to(body, goal), "mine access is connected to the native road graph");
            for (int tick = 0; tick < 6500 && space.dist(world.inspect(body)->position, goal) > .7; ++tick)
                world.step();
            require(space.dist(world.inspect(body)->position, goal) <= .7 && !world.inspect(body)->airborne,
                    "infantry walks between the main road and each mine in both directions");
        }
        world.release();
        require(world.kill(body), "clear mine access route fixture");
        world.step();
        std::cout << field.sites[field.strongholds[team].mine].name << " road access walked both ways\n";
    }
}

void objective_match(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    require(field.sites.size() == 17 && field.props.size() > 500, "battlefield layout incomplete");
    for (std::size_t i = 0; i < field.sites.size(); ++i) {
        const auto &site = field.sites[i];
        const auto &control = match.sites()[i];
        const std::size_t count = site.owner < 0 ? 0 : site.kind == SiteKind::Tower ? 3 : 4;
        for (std::size_t slot = 0; slot < count; ++slot) {
            const auto *guard = world.inspect(control.guards[slot].body);
            if (!guard)
                throw std::runtime_error(site.name + " missing guard " + std::to_string(slot));
            if (site.kind == SiteKind::Tower && slot < 2)
                require(guard->base == "valley:tower_archer" &&
                            world.acoustic_footing(guard->position).object == &world.objects()[site.tower] &&
                            space.dist(guard->position, site.flag) < 24,
                        "every tower lookout is supported by its fortification near the flag");
        }
    }
    require(match.field_alive(0) == 40 && match.field_alive(1) == 40 && world.actors().size() == 140 + field.mounts.size(),
            "incorrect field and garrison rosters");
    for (int team = 0; team < team_count; ++team) {
        const int guards = guard_faction(team);
        require(world.factions()[guards].alive == 30 && world.relation(team, guards) == 1 &&
                    world.relation(guards, team) == 1 && world.relation(1 - team, guards) == -1 &&
                    world.relation(guards, 1 - team) == -1 && world.relation(guards, guard_faction(1 - team)) == -1 &&
                    world.inspect(match.teams()[team].general)->faction == guards,
                "each garrison is separately identified and allied to its own field army");
    }
    require(!match.sites()[field.middle].guards[0].body, "the neutral graveyard starts empty");
    for (const auto &home : field.strongholds)
        require(field.terrain.legal(home.muster) && field.terrain.legal(home.gate),
                "keep approach disconnected");
    for (const auto &site : field.sites)
        require(world.supported(site.flag, .45), "flag has no native footing");
    require(match.join(0, "core:swordsman") && !match.interact(), "remote capture request was admitted");
    const auto player = world.possessed();
    const auto defender = soldier(match, 1);
    const auto original_defender = world.inspect(defender)->position;
    world.ai = world.combat = false;
    advance(match, battleground_preparation_ticks);
    world.combat = false;

    const auto held_yard = field.strongholds[0].graveyards[1];
    const auto fallen_guard = match.sites()[held_yard].guards[0].body;
    require(world.kill(fallen_guard), "could not stage a held-site guard casualty");
    advance(match, 30);
    const auto ready = match.sites()[held_yard].guards[0].ready;
    require(ready == world.stats().ticks + 45 * 30, "an ordinary casualty schedules a held-site replacement");
    place(world, defender, field.sites[held_yard].flag);
    advance(match, ready - world.stats().ticks);
    require(!match.sites()[held_yard].guards[0].body, "ordinary replacement waits for an uncontested perimeter");
    place(world, defender, original_defender);
    advance(match, 30);
    const auto replacement = match.sites()[held_yard].guards[0].body;
    require(replacement != fallen_guard && world.inspect(replacement) &&
                world.inspect(replacement)->faction == guard_faction(0) &&
                match.teams()[0].reinforcements == initial_reinforcements,
            "a held flag replaces the guard without a field ticket");

    place(world, defender, field.sites[field.middle].flag);
    channel(match, field, field.middle);
    require(match.sites()[field.middle].contested && match.sites()[field.middle].assault == -1,
            "a contested flag was channelled");
    place(world, defender, original_defender);
    advance(match, channel_ticks);
    require(match.sites()[field.middle].assault == 0 && match.sites()[field.middle].active_owner() == -1,
            "pending graveyard granted early ownership");
    advance(match, assault_duration(SiteKind::Graveyard));
    require(match.sites()[field.middle].active_owner() == 0, "graveyard did not resolve");
    for (const auto &guard : match.sites()[field.middle].guards) {
        const auto *actor = world.inspect(guard.body);
        require(actor && actor->faction == guard_faction(0) && actor->base == "valley:flag_guard" &&
                    !match.can_control(guard.body), "a secured graveyard gets allied guards outside the field roster");
    }
    require(world.kill(player), "test casualty was rejected");
    match.step();
    require(!world.possessed() && match.respawn_remaining() > 0 && match.teams()[0].reinforcements == 159,
            "death did not charge a reinforcement and queue respawn");
    advance(match, wave_ticks);
    const auto fresh = world.possessed();
    require(fresh && fresh != player &&
                space.dist(world.inspect(fresh)->position, field.sites[field.middle].flag) < 6,
            "player did not respawn at the closest secured graveyard");

    const auto general = match.teams()[1].general;
    require(world.set_actor_value(general, Value::HealthRegen, 0) && world.damage_actor(general, 120),
            "general could not be kept wounded for the ward test");
    const double wounded_health = world.inspect(general)->values.health();
    const auto &enemy_towers = field.strongholds[1].towers;
    const auto tower = enemy_towers[0];
    const auto defenders = match.sites()[tower].guards;
    channel(match, field, tower);
    require(match.sites()[tower].contested && match.sites()[tower].assault < 0,
            "the ground guard contests its tower flag");
    require(world.kill(defenders[2].body), "could not clear the ground guard");
    const auto guard_losses = world.factions()[guard_faction(1)].losses;
    advance(match, channel_ticks);
    require(match.sites()[tower].assault == 0 && match.teams()[1].reinforcements == initial_reinforcements,
            "clearing a ground guard permits the assault without charging a field ticket");
    require(!world.inspect(defenders[0].body) && !world.inspect(defenders[1].body) &&
                std::none_of(match.sites()[tower].guards.begin(), match.sites()[tower].guards.end(),
                             [](const auto &guard) { return static_cast<bool>(guard.body); }) &&
                world.factions()[guard_faction(1)].losses == guard_losses &&
                std::none_of(world.corpses().begin(), world.corpses().end(), [&](const auto &corpse) {
                    return corpse.ref == defenders[0].body.ref || corpse.ref == defenders[1].body.ref;
                }),
            "assault withdraws surviving guards immediately without a casualty or corpse");
    require_wards(match, 1, 4);
    place(world, fresh, field.point(0, 0));
    require(match.take_control(defender), "test defender possession failed");
    channel(match, field, tower);
    require(match.sites()[tower].assault == -1 && match.sites()[tower].active_owner() == 1 &&
                match.teams()[1].reinforcements == initial_reinforcements,
            "defenders could not reclaim their threatened tower");
    const auto restored_guards = match.sites()[tower].guards;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto *guard = world.inspect(restored_guards[i].body);
        require(guard && guard->faction == guard_faction(1) && restored_guards[i].body != defenders[i].body,
                "reclaiming the tower immediately deploys a fresh allied garrison");
    }
    place(world, defender, original_defender);
    require(match.take_control(fresh), "test attacker possession failed");
    require(world.kill(restored_guards[2].body), "could not clear the reclaimed tower ground guard");
    channel(match, field, tower);
    advance(match, assault_duration(SiteKind::Tower));
    require(match.sites()[tower].destroyed && match.teams()[1].reinforcements == 142 &&
                match.teams()[1].standing_towers == 3 && !world.inspect(match.teams()[1].marshals[0]),
            "tower burn failed to debit, weaken and withdraw its marshal");
    require_wards(match, 1, 3);
    require(world.inspect(general)->values.health() == wounded_health, "burning a tower reset general health");
    require(!world.objects()[field.sites[tower].tower].enabled &&
                world.objects()[field.sites[tower].ruin].enabled && !world.inspect(restored_guards[0].body) &&
                !world.inspect(restored_guards[1].body),
            "burned tower did not swap its native geometry");

    const auto old_yard_guards = match.sites()[field.middle].guards;
    for (std::size_t i = 0; i < old_yard_guards.size(); ++i)
        place(world, old_yard_guards[i].body, field.road_point(50. + 3. * i));
    place(world, fresh, field.strongholds[0].muster);
    require(match.take_control(defender), "could not stage the graveyard counterattack");
    channel(match, field, field.middle);
    require(match.sites()[field.middle].assault == 1 &&
                std::none_of(old_yard_guards.begin(), old_yard_guards.end(),
                             [&](const auto &guard) { return world.inspect(guard.body); }),
            "a graveyard assault removes the previous owner's living guards");
    advance(match, assault_duration(SiteKind::Graveyard));
    require(match.sites()[field.middle].active_owner() == 1, "the graveyard changes sides when the assault resolves");
    for (const auto &guard : match.sites()[field.middle].guards)
        require(world.inspect(guard.body) && world.inspect(guard.body)->faction == guard_faction(1),
                "a captured graveyard immediately posts the new owner's guards");
    place(world, defender, original_defender);
    require(match.take_control(fresh), "could not restore the Iron field witness");

    const auto mine = field.strongholds[0].mine;
    channel(match, field, mine);
    advance(match, assault_duration(SiteKind::Mine) + mine_ticks - 1);
    require(match.sites()[mine].active_owner() == 0 && match.teams()[0].reinforcements == 159,
            "mine paid before its full ownership interval");
    match.step();
    require(match.teams()[0].reinforcements == initial_reinforcements,
            "mine income failed to restore capped stock");
    require(match.set_reinforcements(0, -1) && !match.set_reinforcements(0, -2) &&
                !match.set_reinforcements(2, 20), "starting stock accepts only valid factions and ticket amounts");
    require(world.kill(match.teams()[0].captain), "unlimited-side captain casualty was rejected");
    advance(match, mine_ticks);
    require(match.teams()[0].reinforcements == -1 && match.teams()[0].reinforcement_cap == -1,
            "mine income and captain loss preserve unlimited stock");

    require(world.kill(match.teams()[1].captain), "test captain casualty was rejected");
    match.step();
    require(match.teams()[1].reinforcements == 142 - captain_loss && !match.teams()[1].captain,
            "captain loss was not charged once");

    for (std::size_t i = 1; i < enemy_towers.size(); ++i) {
        const auto site = enemy_towers[i];
        require(world.kill(match.sites()[site].guards[2].body), "could not clear the remaining tower ground guard");
        for (const auto handle : world.actors())
            if (const auto *actor = world.inspect(handle);
                actor && actor->faction == 1 && space.dist(actor->position, field.sites[site].flag) < flag_reach)
                place(world, handle, field.strongholds[1].muster);
        channel(match, field, site);
        advance(match, assault_duration(SiteKind::Tower));
        require(match.sites()[site].destroyed && !world.inspect(match.teams()[1].marshals[i]),
                "remaining tower or marshal survived its burn");
        require_wards(match, 1, static_cast<unsigned>(enemy_towers.size() - i - 1));
        require(world.inspect(general)->values.health() == wounded_health, "burning a tower reset general health");
    }
    require_wards(match, 0, 4);
    require(match.result().reason == EndReason::Running, "the final ward burn ended the battle by itself");
}

void tower_fire(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    advance(match, battleground_preparation_ticks);
    world.ai = true;
    const auto tower = field.strongholds[0].towers[0];
    const auto archer = match.sites()[tower].guards[0].body;
    const auto *sentry = world.inspect(archer);
    const auto &h = field.terrain.space();
    const auto &building = world.objects()[field.sites[tower].tower];
    require(sentry && sentry->base == "valley:tower_archer" && !match.can_control(archer),
            "the tower longbow is an autonomous guard");
    const auto post = sentry->position;
    require(world.acoustic_footing(post).object == &building &&
                h.height(post) > field.terrain.height(post) + 2,
            "the longbow is grounded on the actual elevated tower floor");
    for (const auto body : world.actors())
        if (body != archer)
            world.set_ai(body, false);
    require(world.set_relation(guard_faction(0), guard_faction(1), 0, true) &&
                match.join(1, "core:arcanist"), "could not isolate the longbow target");
    const auto target = world.possessed();
    const double normal_reach = catalog.attacks.at(catalog.units.at("core:archer").attack).range;
    const auto ground = h.ground(post);
    const auto inward = h.log(ground, h.ground(building.position));
    const auto frame = h.frame(ground);
    const double outward = std::atan2(-h.dot(inward, frame.east), -h.dot(inward, frame.north));
    bool in_range = false;
    for (int i = 0; i < 13 && !in_range; ++i) {
        const double angle = outward + (i % 2 ? -1 : 1) * ((i + 1) / 2) * .1308996939;
        const auto point = field.terrain.surface(h.offset(ground, 0, 0, 45., angle));
        in_range = h.dist(post, point) > normal_reach + 5 && h.dist(post, point) < 52 &&
                   world.visible_at(h.offset(post, 0, 1.5, 0), h.offset(point, 0, 1., 0)) &&
                   world.teleport(target, point);
    }
    require(in_range, "tower has sightlines beyond normal bow range");
    const double distance = h.dist(post, world.inspect(target)->position);
    const double hp = world.inspect(target)->values.health();
    for (int tick = 0; tick < 150 && world.inspect(target)->values.health() == hp; ++tick)
        match.step();
    require(world.stats().hits > 0 && world.inspect(target)->values.health() < hp &&
                h.dist(post, world.inspect(archer)->position) < .1,
            "longbow lands a native hit beyond regular range without leaving its post");
    std::cout << "Tower longbow hit from " << distance << " m (field bow " << normal_reach << " m)\n";
}

void general_combat(const Catalog &catalog, const Battlefield &field, int team) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    advance(match, battleground_preparation_ticks);
    world.ai = true;
    const auto general = match.teams()[team].general;
    const auto &definition = match.general_definition(team);
    const auto &attack = catalog.attacks.at(definition.attack);
    const bool iron = team == 0;
    require(world.inspect(general)->base == definition.id &&
                definition.id == (iron ? "valley:halvek" : "valley:sereva") &&
                !definition.menu && !definition.reinforce && world.inspect(general)->values.health() >= 1000,
            "general was not deployed as a dedicated boss");
    require(iron ? definition.has(Capability::Aegis) && attack.melee_action == MeleeAction::Overhead
                 : definition.has(Capability::Rune) && attack.mode == AttackMode::Projectile && attack.magical,
            "general is missing its signature attack or ability");
    require_wards(match, team, 4);
    require(match.join(1 - team, "core:arcanist"), "could not join the raiding team");
    const auto raider = world.possessed();
    for (const auto handle : world.actors())
        if (handle != general)
            require(world.set_ai(handle, false), "could not isolate the boss encounter");
    const auto &space = field.terrain.space();
    const double range = iron ? -1.9 : 6.3;
    place(world, raider, field.terrain.surface(space.offset(world.inspect(general)->position, 0, 0, range)));
    constexpr double raider_health = 400;
    require(world.set_actor_value(raider, Value::MaxHealth, raider_health) &&
                world.set_actor_value(raider, Value::HealthCurrent, raider_health),
            "could not prepare the target for the boss attack");
    const auto landed = [&] { return iron ? world.stats().blade_contacts : world.stats().hits; };
    for (int i = 0; i < 120 && !landed(); ++i)
        match.step();
    require(landed() && world.inspect(raider)->values.health() < raider_health,
            "general's AI failed to land its native attack");

    require(world.set_ai(general, false) && world.set_actor_value(general, Value::HealthCurrent, 3),
            "could not prepare the general for the finishing attack");
    require(match.set_reinforcements(team, -1), "could not enable unlimited boss-side reinforcements");
    require(world.use_primary(raider, general), "the finishing cast was rejected");
    advance(match, 24);
    require(match.result().reason == EndReason::General && match.result().winner == 1 - team &&
                match.teams()[team].reinforcements == -1,
            "a native general kill did not end the match immediately");
    const auto last_tick = world.stats().ticks;
    advance(match, 100);
    require(world.stats().ticks == last_tick, "completed battle continued stepping");
}

void session_transfers(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = world.combat = false;
    advance(match, battleground_preparation_ticks);
    world.combat = false;
    require(match.join(0, "core:swordsman"), "initial deployment failed");
    const auto original = world.possessed();
    require(match.join(0, "core:swordsman") && world.possessed() == original,
            "reselecting the current class changed bodies");
    require(match.join(0, "core:arcanist") && world.possessed() != original &&
                world.inspect(original)->controller == Controller::SquadAI &&
                match.player_role() == "core:arcanist",
            "class change did not transfer control to a field soldier");
    const auto caster = world.possessed();
    require(!match.join(2, "core:arcanist") && !match.join(0, "valley:halvek") &&
                !match.join(0, "core:catapult") &&
                !match.take_control(match.teams()[0].general) && world.possessed() == caster,
            "invalid team, class or officer changed possession");

    place(world, caster, field.sites[field.middle].flag);
    require(match.interact(), "initial flag interaction failed");
    advance(match, channel_ticks / 2);
    require(match.sites()[field.middle].channelled > 0, "fixture did not start a flag channel");
    require(match.join(1, "core:archer") && world.inspect(world.possessed())->faction == 1 &&
                world.inspect(caster)->controller == Controller::SquadAI && match.player_role() == "core:archer",
            "team switch did not update the assigned team and class");
    advance(match, channel_ticks);
    require(match.sites()[field.middle].assault < 0 && match.sites()[field.middle].channelled == 0,
            "the former player's flag channel survived the team switch");
    require(match.field_alive(0) == field_size && match.field_alive(1) == field_size &&
                match.teams()[0].reinforcements == initial_reinforcements &&
                match.teams()[1].reinforcements == initial_reinforcements,
            "control transfers changed field strength or reinforcement stock");

    for (auto body : world.actors())
        if (const auto *actor = world.inspect(body); actor && actor->faction == 0 && actor->base == "core:infiltrator")
            require(world.kill(body), "could not stage a class with no live soldiers");
    match.step();
    require(match.join(0, "core:infiltrator") && !world.possessed() && match.player_team() == 0 &&
                match.player_role() == "core:infiltrator" && match.respawn_remaining() > 0,
            "unavailable class could not be selected for the next wave");
    advance(match, wave_ticks + 60);
    const auto infiltrator = world.possessed();
    require(infiltrator && world.inspect(infiltrator)->base == "core:infiltrator" &&
                world.inspect(infiltrator)->faction == 0,
            "pending deployment entered the wrong role or team");
    require(world.kill(infiltrator), "could not stage a waiting player");
    match.step();
    match.observe();
    advance(match, wave_ticks + 60);
    require(match.player_team() == -1 && match.player_role().empty() && !world.possessed() &&
                !match.take_control(infiltrator) && match.field_alive(0) == field_size,
            "observer mode retained the former player's respawn or accepted a stale handle");
    require(match.take_control(soldier(match, 1)) && match.player_team() == 1,
            "observer could not possess a live field soldier");
}

void attrition_match(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = world.combat = false;
    advance(match, battleground_preparation_ticks);
    world.combat = false;
    require(match.set_reinforcements(0, -1) && match.set_reinforcements(1, 147) &&
                match.teams()[1].reinforcement_cap == 147, "each team accepts its own starting cap");
    require(world.kill(soldier(match, 0)), "unlimited-side field casualty was rejected");
    require(world.kill(match.teams()[1].captain), "attrition captain casualty was rejected");
    for (int wave = 0; wave < 4; ++wave) {
        while (auto body = soldier(match, 1))
            require(world.kill(body), "field casualty was rejected");
        advance(match, wave_ticks + 32);
    }
    require(match.teams()[0].reinforcements == -1 && match.teams()[1].reinforcements == 0 &&
                match.result().reason == EndReason::Reinforcements &&
                match.result().winner == 0 && world.inspect(match.teams()[1].general),
            "reinforcement depletion did not decide the match independently of the general");
}

void channel_continuity(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = world.combat = false;
    advance(match, battleground_preparation_ticks);
    world.combat = false;
    const auto site = field.middle;
    require(match.join(0, "core:swordsman"), "could not deploy the first flag claimant");
    place(world, world.possessed(), field.sites[site].flag);
    require(match.interact(), "first claimant could not activate the flag");
    advance(match, channel_ticks - 1);
    require(match.sites()[site].channelled == channel_ticks - 1 && match.sites()[site].assault < 0,
            "a flag requires a full channel before assault begins");

    require(match.join(0, "core:archer"), "could not deploy a second claimant on the same team");
    place(world, world.possessed(), field.sites[site].flag);
    require(match.interact(), "replacement claimant could not activate the flag");
    match.step();
    require(match.sites()[site].channelled == 1 && match.sites()[site].assault < 0,
            "a replacement claimant inherited another actor's capture progress");

    advance(match, channel_ticks / 2);
    const auto enemy = soldier(match, 1);
    place(world, enemy, field.sites[site].flag);
    match.step();
    require(match.sites()[site].contested && match.sites()[site].channelled == 0,
            "a new defender did not interrupt capture progress");
    place(world, enemy, field.strongholds[1].muster);
    advance(match, channel_ticks - 1);
    require(match.sites()[site].assault < 0, "an interrupted capture resolved before a fresh channel");
    match.step();
    require(match.sites()[site].assault == 0, "a fresh uninterrupted channel did not start the assault");
}

void adaptive_field_combat(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &assets) {
    using namespace combat_ai;
    auto profiles = load_profiles(assets / "core/combat_ai.lua");
    // A single action per class makes the test independent of exploration.
    for (auto &profile : profiles)
        profile.count = 1;
    Learner learner(std::move(profiles), {});
    learner.mode(Mode::Learn);
    Match match(catalog, field);
    auto &world = match.world();
    world.attach_combat_ai(&learner);
    const auto bot = soldier(match, 0);
    const auto hostile = soldier(match, 1);
    require(bot && hostile, "Valley learner fixture needs two field soldiers");
    advance(match, battleground_preparation_ticks);
    require(!learner.last_choice(bot.ref), "Valley bot trained before the gates opened");

    const auto &space = field.terrain.space();
    const auto flag = field.sites[field.middle].flag;
    const auto at = field.road_point(20.);
    const auto other = field.road_point(26.);
    place(world, bot, at);
    place(world, hostile, other);
    world.set_ai(hostile, false);
    require(world.set_tactical_order(bot, other, 18., 12., false, TacticalOrder::Combat::Adaptive),
            "Valley field combat order failed");
    for (unsigned i = 0; i < sight_refresh_ticks + decision_ticks && !learner.last_choice(bot.ref); ++i)
        match.step();
    require(learner.last_choice(bot.ref), "Valley field order suppressed learning in contact");

    place(world, bot, flag);
    place(world, hostile, field.strongholds[1].muster);
    match.step();
    require(match.sites()[field.middle].claimant == bot && world.inspect(bot)->combat_ai_suspended &&
                !learner.last_choice(bot.ref), "Valley flag claimant kept an adaptive command");
    for (unsigned i = 0; i < channel_ticks && match.sites()[field.middle].assault < 0; ++i)
        match.step();
    require(match.sites()[field.middle].assault == 0 && !world.inspect(bot)->combat_ai_suspended,
            "Valley capture did not release its learner suspension");
    require(match.sites()[field.middle].assault_credit && learner.stats().objective_rewards > 0,
            "the successful channel rewards its claimant and retains credit through the assault timer");
}

void opening_income(const Catalog &catalog, Battlefield field) {
    auto &mine = field.sites[field.strongholds[0].mine];
    mine.owner = 0;
    field.props[mine.banner].faction = 0;
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = world.combat = false;
    require(world.kill(soldier(match, 0)), "could not stage an opening field casualty");
    match.step();
    require(match.teams()[0].reinforcements == initial_reinforcements - 1,
            "an initially held mine paid on the first tick");
    advance(match, mine_ticks - 2);
    require(match.teams()[0].reinforcements == initial_reinforcements - 1,
            "an initially held mine paid before its first full income interval");
    match.step();
    require(match.teams()[0].reinforcements == initial_reinforcements,
            "an initially held mine missed its first full income interval");

    require(match.set_reinforcements(0, 0) && match.set_reinforcements(1, 0), "zero-stock fixture failed");
    match.step();
    require(match.result().reason == EndReason::Draw && match.result().winner < 0,
            "simultaneous ticket exhaustion should draw");
    const auto ended = world.stats().ticks;
    advance(match, wave_ticks);
    require(world.stats().ticks == ended && !match.join(0, "core:swordsman"),
            "an ended match admitted play or advanced its clock");
}

void starting_caves(const Catalog &catalog, const Battlefield &field, bool diagnose = false) {
    Match match(catalog, field);
    const auto &world = match.world();
    constexpr std::array<unsigned, playable_roles.size()> expected{8, 8, 7, 6, 6, 5};
    std::array<std::array<unsigned, playable_roles.size()>, team_count> roles{};
    const auto held = field.strongholds[0].graveyards[1];
    std::vector<std::pair<Handle, h3::Vec>> ground_guards;
    for (const auto &guard : match.sites()[held].guards)
        if (const auto *actor = world.inspect(guard.body))
            ground_guards.emplace_back(guard.body, actor->position);
    const auto tower = field.strongholds[0].towers[0];
    const auto lookout = match.sites()[tower].guards[0].body;
    const auto perch = world.inspect(lookout)->position;
    const auto &space = field.terrain.space();
    for (const auto &start : field.starts) {
        const auto inside = space.offset(start.muster, 0., 2.1, 0.);
        const auto stone = space.offset(start.muster, 0., 6.3, 0.);
        const auto surface = field.terrain.surface(start.muster);
        const auto approach = start.point(field.terrain, 0., 8.);
        require(field.terrain.underground(inside) && !field.terrain.solid_at(inside) &&
                    field.terrain.solid_at(stone) && space.height(surface) > space.height(inside) + 10. &&
                    world.precipitation_blocked(inside, space.height(surface) + 1.) &&
                    !field.terrain.foundation_opening(start.muster) && field.terrain.foundation_opening(approach),
                "starting cave needs an excavated air volume, intact ridge overhead and open trench");
        const auto &faces = field.terrain.excavation_faces();
        require(std::any_of(faces.begin(), faces.end(), [&](const auto &face) {
                    return space.dist(start.gate, face[0]) < 15. &&
                           std::abs(start.progress(field.terrain, face[0])) < 1. &&
                           space.height(face[0]) - space.height(face[2]) > 1.;
                }),
                "the cave mouth must join its ceiling to the exposed ridge");
    }
    for (auto handle : world.actors()) {
        if (!match.can_control(handle))
            continue;
        const auto &actor = *world.inspect(handle);
        const auto role = std::find(playable_roles.begin(), playable_roles.end(), actor.base);
        require(role != playable_roles.end(), "unexpected opening class");
        ++roles[actor.faction][role - playable_roles.begin()];
        require(field.starts[actor.faction].progress(field.terrain, actor.position) < -9. &&
                    field.terrain.underground(actor.position),
                "field soldier spawned outside the cave muster");
    }
    require(roles[0] == expected && roles[1] == expected, "opening class roles differ between sides");
    require(match.countdown() == 10. && !world.combat, "cave countdown must start at ten seconds");
    std::vector<double> furthest(ground_guards.size());
    double lookout_furthest = 0;
    for (int tick = 0; tick < battleground_preparation_ticks - 1; ++tick) {
        match.step();
        for (std::size_t i = 0; i < ground_guards.size(); ++i)
            if (const auto *guard = world.inspect(ground_guards[i].first);
                guard && space.dist(guard->position, field.sites[held].flag) < flag_reach)
                furthest[i] = std::max(furthest[i], space.dist(guard->position, ground_guards[i].second));
        if (const auto *guard = world.inspect(lookout))
            lookout_furthest = std::max(lookout_furthest, space.dist(guard->position, perch));
    }
    if (diagnose) {
        for (std::size_t i = 0; i < ground_guards.size(); ++i) {
            const auto [handle, start] = ground_guards[i];
            const auto *actor = world.inspect(handle);
            const auto &post = match.sites()[held].guards[i];
            const auto control = world.actor_control_report(handle);
            std::cout << "Guard " << i << ": alive=" << bool(actor)
                      << " max-patrol=" << furthest[i] << " patrol-points=" << post.patrol.size()
                      << " post=" << post.post << " next=" << post.patrol_at
                      << " scripted=" << world.externally_controlled(handle);
            if (actor)
                std::cout << " endpoint=" << space.dist(actor->position, start)
                          << " flag-distance=" << space.dist(actor->position, field.sites[held].flag)
                          << " moving=" << actor->moving << " target=" << actor->target.ref
                          << " path-failed=" << actor->path_failed;
            if (control)
                std::cout << " reason=" << control->reason << " error=" << control->error;
            std::cout << '\n';
        }
        std::cout << "Lookout maximum displacement=" << lookout_furthest << '\n';
    }
    require(std::any_of(furthest.begin(), furthest.end(), [](double distance) { return distance > .7; }),
            "ground guards did not patrol within the flag's reach during preparation");
    require(world.inspect(lookout) && lookout_furthest < .1,
            "the tower lookout left its post during preparation");
    std::array<unsigned, team_count> waiting{};
    for (auto handle : world.actors()) {
        if (!match.can_control(handle))
            continue;
        const auto &actor = *world.inspect(handle);
        const double progress = field.starts[actor.faction].progress(field.terrain, actor.position);
        require(progress < -.4, "AI moved through a closed cave gate");
        if (progress > -12.)
            ++waiting[actor.faction];
    }
    std::cout << "Valley AI at the closed gates " << waiting[0] << '/' << waiting[1] << '\n';
    for (int team = 0; team < team_count; ++team)
        require(waiting[team] >= 32 && world.objects()[field.starts[team].barrier].enabled,
                "AI did not muster behind a closed cave gate");
    match.step();
    require(match.countdown() == 0. && world.combat, "opening the cave gates did not start combat");
    for (const auto &start : field.starts)
        require(!world.objects()[start.barrier].enabled, "cave gate stayed closed");
    advance(match, 13 * 30);
    std::array<unsigned, team_count> departed{};
    for (auto handle : world.actors()) {
        if (!match.can_control(handle))
            continue;
        const auto &actor = *world.inspect(handle);
        if (field.starts[actor.faction].progress(field.terrain, actor.position) > 12.)
            ++departed[actor.faction];
    }
    std::cout << "Valley AI past the open gates " << departed[0] << '/' << departed[1] << '\n';
    require(departed[0] >= 30 && departed[1] >= 30, "field company stalled inside a cave after opening");
    for (auto handle : world.actors()) {
        if (!match.can_control(handle))
            continue;
        const auto &actor = *world.inspect(handle);
        const auto &start = field.starts[actor.faction];
        if (start.progress(field.terrain, actor.position) <= 24.)
            continue;
        const auto [east, north, height] = space.fermi(actor.position);
        if (std::abs(east - road_center(north)) > 19. && actor.tactical_order) {
            const auto [dest_east, dest_north, dest_height] = space.fermi(actor.tactical_order->destination);
            require(std::abs(dest_east - road_center(dest_north)) < .1 &&
                        std::abs(std::abs(dest_north) - starting_cave_north) < 8.,
                    "soldier left the cave and cut across the hillside before joining the road");
        }
    }
}

void deployment_objective(const Catalog &catalog, const Battlefield &field, int team) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = world.combat = false;
    const auto &space = field.terrain.space();
    const auto flag = field.sites[field.middle].flag;
    require(match.join(team, "core:swordsman"), "could not join a fresh field deployment");
    const auto soldier = world.possessed();
    const auto start = world.inspect(soldier)->position;
    const auto &cave = field.starts[team];
    const auto frame = space.frame(cave.gate, cave.yaw);
    const double lane = space.dot(frame.east, space.log(cave.gate, start));
    const auto opening = cave.point(field.terrain, lane, 5.);
    for (unsigned tick = 0; tick < battleground_preparation_ticks; ++tick) {
        steer_toward(world, soldier, opening);
        match.step();
    }
    const double closed_gate = cave.progress(field.terrain, world.inspect(soldier)->position);
    std::cout << "Valley player stopped at the closed gate, team " << team << ", progress " << closed_gate << '\n';
    require(closed_gate < -.3 && closed_gate > -2., "the closed cave gate did not stop native player movement");
    world.combat = false;
    const double side = team == 0 ? 1. : -1.;
    const auto junction = field.road_point(side * starting_cave_north);
    for (int tick = 0; tick < 650 && space.dist(world.inspect(soldier)->position, junction) > .7; ++tick) {
        steer_toward(world, soldier, junction);
        match.step();
    }
    world.player_intent({.cancelled = true});
    const auto &exit = *world.inspect(soldier);
    const double remaining = space.dist(exit.position, junction);
    std::cout << "Valley player to road, team " << team << ", progress "
              << cave.progress(field.terrain, exit.position) << ", remaining " << remaining << " m\n";
    require(!exit.airborne && remaining <= .7,
            "the player could not walk directly from the cave through the gate to the road");
    const auto road = field.road_point(side * 43.);
    require(world.move_to(soldier, road), "the native route owner rejected the deployment to the Frostbrook approach");
    for (int tick = 0; tick < 3300 && space.dist(world.inspect(soldier)->position, road) > .18; ++tick)
        match.step();
    require(space.dist(world.inspect(soldier)->position, road) <= .18, "the field soldier did not reach the approach road");

    // A player follows the signed road past the garrison, then crosses on
    // the actual deck. A fixed route to the flag can run into an idle guard.
    for (int tick = 0; tick < 550 && match.nearby_flag() != field.middle; ++tick) {
        const auto position = world.inspect(soldier)->position;
        const double north = space.fermi(position)[1];
        steer_toward(world, soldier, field.road_point(north - side * .8));
        match.step();
    }
    world.player_intent({.cancelled = true});
    const double march_time = world.time();
    const auto arrived = world.inspect(soldier)->position;
    const auto [east, north, height] = space.fermi(arrived);
    std::cout << "Driftstone approach, team " << team << ", after " << march_time << " s at " << east << ", "
              << north << ", " << height << ", " << space.dist(arrived, flag) << " m from flag, failures "
              << world.stats().path_failures << '\n';
    require(space.dist(start, arrived) > 150. && match.nearby_flag() == field.middle && match.interact(),
            "the field soldier could not march from deployment to the central objective");
    advance(match, channel_ticks + assault_duration(SiteKind::Graveyard));
    require(match.sites()[field.middle].active_owner() == team && world.kill(soldier),
            "the marched claimant did not secure Driftstone before the respawn check");
    advance(match, wave_ticks + 60);
    const auto fresh = world.possessed();
    require(fresh && fresh != soldier && space.dist(world.inspect(fresh)->position, flag) < 6. &&
                match.teams()[team].reinforcements == initial_reinforcements - 1 && match.field_alive(team) == field_size,
            "a fresh field soldier did not rejoin the captured graveyard from the next wave");
    std::cout << "Team " << team << " marched from deployment in " << march_time
              << " s, secured Driftstone, and respawned at the objective\n";
}
} // namespace

int main(int argc, char **argv) {
    try {
        const bool bunker_test = argc == 3 && std::string_view(argv[2]) == "bunker-roofs";
        const bool stair_probe = argc == 3 && std::string_view(argv[2]) == "stair-probe";
        const bool stair_overlap = argc == 3 && std::string_view(argv[2]) == "stair-overlap";
        const bool structure_test = argc == 3 && std::string_view(argv[2]) == "structure-routes";
        const bool one_structure_test = argc == 4 && std::string_view(argv[2]) == "structure-route";
        const bool mine_test = argc == 3 && std::string_view(argv[2]) == "mine-approaches";
        const bool retreat_test = argc == 3 && std::string_view(argv[2]) == "bridge-retreat";
        const bool native_retreat_test = argc == 3 && std::string_view(argv[2]) == "bridge-retreat-native";
        const bool cave_test = argc == 3 && std::string_view(argv[2]) == "starting-caves";
        const bool survey_test = argc == 3 && std::string_view(argv[2]) == "source-survey";
        const bool north_hall_test = argc == 3 && std::string_view(argv[2]) == "source-north-hall";
        const bool south_hall_test = argc == 3 && std::string_view(argv[2]) == "source-south-hall";
        const bool bridge_test = argc == 3 && std::string_view(argv[2]) == "source-bridge";
        const bool south_bridge_test = argc == 3 && std::string_view(argv[2]) == "source-south-bridge";
        const bool source_bunkers_test = argc == 3 && std::string_view(argv[2]) == "source-bunkers";
        const bool source_towers_test = argc == 3 && std::string_view(argv[2]) == "source-towers";
        // A candidate pack can be checked without changing the playable pack.
        const bool candidate_catalog = argc == 4 && std::string_view(argv[2]) == "candidate-catalog";
        const bool candidate_bunkers = argc == 4 && std::string_view(argv[2]) == "candidate-bunkers";
        const bool candidate_south_bridge = argc == 4 && std::string_view(argv[2]) == "candidate-south-bridge";
        const bool candidate_north_bridge = argc == 4 && std::string_view(argv[2]) == "candidate-north-bridge";
        const bool candidate_towers = argc == 4 && std::string_view(argv[2]) == "candidate-towers";
        const bool candidate_tower_probe = (argc == 4 || argc == 5) &&
                                           std::string_view(argv[2]) == "candidate-tower-probe";
        require(argc == 2 || bunker_test || stair_probe || stair_overlap || structure_test || one_structure_test || mine_test || retreat_test || native_retreat_test || cave_test || survey_test ||
                    north_hall_test || south_hall_test || bridge_test || south_bridge_test || source_bunkers_test ||
                    source_towers_test || candidate_catalog ||
                    candidate_bunkers || candidate_south_bridge || candidate_north_bridge || candidate_towers || candidate_tower_probe,
                "source directory argument required");
        const auto assets = std::filesystem::path(argv[1]) / "assets";
        const auto pack = candidate_catalog || candidate_bunkers || candidate_south_bridge || candidate_north_bridge ||
                                  candidate_towers || candidate_tower_probe
                              ? std::filesystem::path(argv[3]) : assets / "valley";
        const auto catalog = load_catalog(assets, {}, pack, "valley:rimegate");
        require(std::none_of(catalog.maps.begin(), catalog.maps.end(),
                             [](const MapRecipe &map) { return map.id == "valley:rimegate"; }),
                "the standalone map entered the sandbox catalog");
        if (candidate_catalog) return 0;
        if (south_bridge_test) { probe_south_footbridge(catalog); return 0; }
        if (source_bunkers_test) { source_bunker_probe(catalog); return 0; }
        if (candidate_bunkers) { source_bunker_probe(catalog); return 0; }
        if (candidate_south_bridge) { probe_south_footbridge(catalog); return 0; }
        if (candidate_north_bridge) { source_bridge_route(catalog); return 0; }
        if (candidate_towers) { source_tower_routes(catalog, true); return 0; }
        if (candidate_tower_probe) {
            std::cout << std::unitbuf;
            return probe_source_tower(catalog, argc == 5 ? std::stoul(argv[4]) : 0) ? 0 : 1;
        }
        if (survey_test || north_hall_test || south_hall_test || bridge_test || source_towers_test) {
            if (survey_test) source_survey_grid(catalog);
            if (north_hall_test) source_north_hall(catalog);
            if (south_hall_test) source_south_hall(catalog);
            if (bridge_test) source_bridge_route(catalog);
            if (source_towers_test) source_tower_routes(catalog, true);
            return 0;
        }
        const Battlefield field;
        if (retreat_test || native_retreat_test) { bridge_retreat(catalog, field, true, native_retreat_test); return 0; }
        if (cave_test) { starting_caves(catalog, field, true); return 0; }
        if (stair_probe || stair_overlap) {
            std::cout << std::unitbuf;
            probe_emberwatch_stairs(catalog, field, stair_overlap);
            return 0;
        }
        if (bunker_test) {
            bunker_roofs(catalog, field);
            return 0;
        }
        if (structure_test || one_structure_test || mine_test) {
            if (structure_test || one_structure_test) authored_structure_routes(catalog, field, one_structure_test ? argv[3] : "");
            if (mine_test) mine_approach_routes(catalog, field);
            return 0;
        }
        adaptive_field_combat(catalog, field, assets);
        pass_routes(field);
        source_landmark_relationships(field);
        back_passages(catalog, field);
        frostbrook_crossings(catalog, field);
        frostbrook_wading(catalog, field);
        frostbrook_causeway(catalog, field);
        siege_routes(catalog, field);
        bridge_retreat(catalog, field);
        bridge_retreat(catalog, field, false, true);
        frostbrook_tower_entries(catalog, field);
        bunker_roofs(catalog, field);
        frostbrook_objective_separation(catalog, field);
        building_entries(catalog, field);
        channel_continuity(catalog, field);
        opening_income(catalog, field);
        starting_caves(catalog, field);
        deployment_objective(catalog, field, 0);
        deployment_objective(catalog, field, 1);
        objective_match(catalog, field);
        tower_fire(catalog, field);
        session_transfers(catalog, field);
        general_combat(catalog, field, 0);
        general_combat(catalog, field, 1);
        attrition_match(catalog, field);
        std::cout << "Valley objectives, class and team transfers, observer, boss encounters and attrition passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
