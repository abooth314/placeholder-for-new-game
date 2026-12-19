#include "ai/combat_learner.hpp"
#include "modes/gulch/match.hpp"
#include "modes/starting_area.hpp"
#include "world/landscape_data.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace curved;
using namespace curved::gulch;

namespace {
class UnavailableAutonomousCompute final : public combat_ai::Compute {
  public:
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput>) override { return false; }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput>) override { return combat_ai::Poll::Failed; }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "intentionally unavailable autonomous decision fixture"; }
};

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void height_source_test(const Catalog &catalog) {
    // Identically typed authored tables are shared within one catalog only.
    // A retained callback must also work after another catalog is selected.
    const auto first = catalog.landscape_content;
    auto second = std::make_shared<LandscapeContent>();
    second->tables = first->tables;
    auto &base = second->tables.at("gulch/authored/landform-hpp/bases").records.at(0);
    const auto &hall = base.array.at(1).array;
    const double w = hall.at(0).number, n = hall.at(1).number;
    base.array.at(1).array.at(2).number += 4.;
    const auto grade = [](const auto &source) {
        LandscapeEvaluation selected(source);
        return field_recipe().layout->height;
    };
    const auto original = grade(first);
    const auto changed = grade(second);
    {
        LandscapeEvaluation selected(first);
        unsigned tested = 0;
        const auto compare = [&](double w,double n) {
            const auto expected=std::bit_cast<std::uint64_t>(reference_height(w,n));
            check(std::bit_cast<std::uint64_t>(original(w,n))==expected,
                  "Gulch coverage skipped an active height contribution");
            check(std::bit_cast<std::uint64_t>(original(w,n))==expected,
                  "Gulch cached height changed a coordinate");
            ++tested;
        };
        for (int n=-408;n<=408;n+=8)
            for (int w=-408;w<=408;w+=8) {
                compare(w,n);
                compare(w+3.15,n-1.4);
            }
        for (int n=-320;n<=320;n+=2)
            for (int w=-140;w<=140;w+=2)
                compare(w+.093,n-.161);
        std::cout << "Gulch height comparisons " << tested << '\n';
    }
    const double expected = original(w,n);
    for (int i = 0; i < 4; ++i) {
        check(std::abs(changed(w,n)-expected-4.) < 1e-7, "New hall height overlaid by a retired table");
        check(original(w,n)==expected, "Gulch height source leaked between catalogs");
    }
}

void run(Match &match, Tick ticks) {
    for (Tick t = 0; t < ticks; ++t)
        match.step();
}

void place(World &world, Handle body, h3::Vec point) {
    // Authored underground goals need the nearby native floor, not an
    // unsupported coordinate which teleport would project onto the hilltop.
    const auto floor = world.walking_surface(point, point, .58);
    check(world.teleport(body, floor.value_or(point)), "fixture position admits native clearance and support");
    check(world.terrain().space().dist(world.inspect(body)->position, point) < .4,
          "fixture placement keeps the requested storey");
}

void test_scale(const Battlefield &field) {
    struct Control {
        const char *name;
        h3::Vec from, to;
        double reference;
    };
    const std::array controls{
        Control{"north flag to speed station", field.flags[0], field.approach_point(0, Lane::Tunnel, 2), 83.7372},
        Control{"south flag to speed station", field.flags[1], field.approach_point(1, Lane::Tunnel, 2), 82.9096},
        Control{"between speed stations", field.approach_point(0, Lane::Tunnel, 2),
                field.approach_point(1, Lane::Tunnel, 2), 407.2665},
        Control{"north hut span", field.pickups[2], field.pickups[4], 157.3564},
        Control{"south hut span", field.pickups[3], field.pickups[5], 191.0312},
        // WorldSafeLocs 7052/7053 at the pinned Retail remaster positions.
        Control{"north flag to graveyard", field.flags[0], field.yards[0], 143.4374},
        Control{"south flag to graveyard", field.flags[1], field.yards[1], 141.4442},
        Control{"north speed station to graveyard", field.approach_point(0, Lane::Tunnel, 2), field.yards[0], 92.3330},
        Control{"south speed station to graveyard", field.approach_point(1, Lane::Tunnel, 2), field.yards[1], 82.1073},
        Control{"between restoration huts", field.pickups[2], field.pickups[3], 261.4743},
        Control{"between fury huts", field.pickups[4], field.pickups[5], 234.1096}};
    for (const auto &control : controls) {
        const double metres = field.terrain.space().dist(control.from, control.to);
        const double error = std::abs(metres - control.reference) / control.reference;
        std::cout << control.name << ' ' << metres << " m / " << control.reference << " m (" << error * 100.
                  << "%)\n";
        check(error < .04, "survey control separation is within four percent");
    }
    const auto &space = field.terrain.space();
    std::array<double, team_count> across{}, along{};
    for (int team = 0; team < team_count; ++team) {
        const auto mouth = space.ground(field.tunnel_mouths[team]);
        const auto axes = space.frame(mouth, tunnel_cut(team).yaw);
        const auto gate = space.ground(field.approach_point(team, Lane::Ramp, ramp_entry_leg));
        const auto offset = space.log(mouth, gate);
        across[team] = space.dot(offset, axes.east);
        along[team] = space.dot(offset, axes.north);
        std::cout << "Team " << team << " outer ramp " << across[team] << " m across, " << along[team]
                  << " m along from the tunnel mouth\n";
    }
    check(across[0] > 30. && std::abs(across[0] - across[1]) < .3 && std::abs(along[0] - along[1]) < .3,
          "the two outer ramp entrances have matching spacing and setback relative to their tunnels");
}

// Use the normal possessed-actor input and collision to follow the measured
// route center. A failed route reports the actual foot position and target.
double walk(World &world, Handle body, h3::Vec target, double reach = .58, double maximum_pace = 1.) {
    const auto &space = world.terrain().space();
    double walked = 0.;
    for (unsigned tick = 0; tick < 380; ++tick) {
        const auto p = world.inspect(body)->position;
        if (space.dist(p, target) < reach)
            return walked;
        const auto axes = space.frame(p);
        const auto ray = space.log(space.ground(p), space.ground(target));
        const double x = space.dot(ray, axes.east), z = space.dot(ray, axes.north);
        const double norm = std::max(.01, std::hypot(x, z));
        const double pace = std::min(maximum_pace, norm / .25);
        world.player_intent({.east = pace * x / norm, .north = pace * z / norm, .target = {}});
        world.step();
        walked += space.dist(p, world.inspect(body)->position);
    }
    const auto a = space.fermi(world.inspect(body)->position), b = space.fermi(target);
    std::cerr << "Stopped at " << a[0] << ", " << a[1] << ", " << a[2] << " toward " << b[0] << ", " << b[1]
              << ", " << b[2] << "\n";
    throw std::runtime_error("Possessed actor could not follow the Gulch approach");
}

void test_routes(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = false;
    world.combat = false;
    world.reinforce_rate = 0;
    for (int team = 0; team < team_count; ++team)
        for (const auto gate : field.barriers[team])
            world.set_prop_enabled(world.objects()[gate].handle, false);
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const auto start = field.hall_point(team, 0., hall::floor, -5.);
        const auto body = world.spawn(roles[0], team, start, bases[team].yaw);
        check(bool(body) && world.possess(body), "native route test spawned in the flag hall");
        check(world.set_value(body, Value::MoveSpeed, run_speed), "reference run speed");
        const auto point = [&](HallSite site) { return field.hall_point(team, site); };
        const auto lobby_route = std::array{
            hall::lobby_door, HallSite{-18.7, hall::floor, 1.4}, hall::ramp_foot,
            HallSite{-18.7, 2.13, 8.16}, HallSite{-18.7, hall::connector_floor, 12.85},
            hall::connector_turn};
        for (const auto lane : {Lane::Tunnel, Lane::Ramp, Lane::Graveyard}) {
            place(world, body, start);
            const auto route = approach(team, lane);
            double distance = 0.;
            if (lane == Lane::Tunnel) {
                distance += walk(world, body, field.gates[team]);
                distance += walk(world, body, point({0., hall::floor, 15.2}));
            } else if (lane == Lane::Ramp) {
                for (const auto site : lobby_route)
                    distance += walk(world, body, point(site));
                distance += walk(world, body, point(hall::connector_gate));
            } else {
                distance += walk(world, body, point(hall::lobby_door));
                distance += walk(world, body, point(hall::lobby_gate));
            }
            for (std::size_t leg = 0; leg < route.size(); ++leg)
                distance += walk(world, body, field.approach_point(team, lane, leg));
            std::cout << "Team " << team << " lane " << static_cast<int>(lane) << " walked " << distance
                      << " m\n";
            for (std::size_t leg = route.size(); leg-- > 0;)
                walk(world, body, field.approach_point(team, lane, leg));
            if (lane == Lane::Tunnel) {
                walk(world, body, point({0., hall::floor, 15.2}));
                walk(world, body, field.gates[team]);
            } else if (lane == Lane::Ramp) {
                walk(world, body, point(hall::connector_gate));
                for (auto site = lobby_route.rbegin(); site != lobby_route.rend(); ++site)
                    walk(world, body, point(*site));
            } else {
                walk(world, body, point(hall::lobby_gate));
                walk(world, body, point(hall::lobby_door));
            }
            walk(world, body, start);
        }

        walk(world, body, point(hall::lobby_door));
        walk(world, body, point(hall::lobby_gate));
        walk(world, body, field.approach_point(team, Lane::Graveyard, 0));
        for (const auto site : forecourt_rise(team))
            walk(world, body, field.surface(site));
        walk(world, body, field.approach_point(team, Lane::Ramp, 0));
        walk(world, body, point(hall::connector_gate));
        check(space.height(world.inspect(body)->position) > bases[team].hall.height + 3.7,
              "the outside forecourt links the lobby to the higher connector");
        check(std::abs(space.height(field.balconies[team]) -
                       space.height(field.approach_point(team, Lane::Ramp, ramp_crossing_leg))) < .35,
              "the flag room balcony and the upper crossing sit on the same level");
        walk(world, body, field.approach_point(team, Lane::Ramp, 0));
        const auto forecourt = forecourt_rise(team);
        for (auto site = forecourt.rbegin(); site != forecourt.rend(); ++site)
            walk(world, body, field.surface(*site));
        walk(world, body, field.approach_point(team, Lane::Graveyard, 0));
        walk(world, body, point(hall::lobby_gate));

        const auto cut = tunnel_cut(team);
        const auto mouth = field.tunnel_mouths[team];
        const double above_lane = -tunnel_fence_depth - 3.4;
        const auto upper = [&](double across, double along) {
            return field.terrain.surface(space.offset(mouth, across, 0., along, cut.yaw));
        };
        const auto below = space.offset(mouth, 0., tunnel_floor_pitch[team] * above_lane + 1.5,
                                        above_lane, cut.yaw);
        check(field.terrain.terrain_overhead(below) && !field.terrain.solid_at(below) &&
                  !field.terrain.ground_hole(upper(0., above_lane)) &&
                  space.height(upper(0., above_lane)) - space.height(below) > 5.,
              "the entrance runs under intact terrain with separate lower clearance");
        place(world, body, upper(-8.4, above_lane));
        walk(world, body, upper(0., above_lane));
        walk(world, body, upper(8.4, above_lane));
        place(world, body, upper(0., -tunnel_fence_depth - 1.4));
        const auto before = space.log(mouth, space.ground(world.inspect(body)->position));
        const auto target = upper(0., -tunnel_fence_depth + 3.);
        const auto ground = space.ground(world.inspect(body)->position);
        const auto forward = space.log(ground, space.ground(target));
        const auto frame = space.frame(ground);
        const double distance = space.norm(forward);
        check(world.jump(body), "jump toward the fence above the entrance");
        for (auto tick = 0U; tick < seconds(2); ++tick) {
            world.player_intent({.east = space.dot(forward, frame.east) / distance,
                                 .north = space.dot(forward, frame.north) / distance, .target = {}});
            world.step();
        }
        const auto after = space.log(mouth, space.ground(world.inspect(body)->position));
        check(space.dot(after - before, space.frame(mouth, cut.yaw).north) < 1.4,
              "a normal jump cannot clear the fence over the tunnel");

        if (team == 0) {
            // The source SmallRoom has two court connections. The native
            // hall compresses them into separate openings under one arch.
            const auto door = [&](double across, double along) {
                return point({across, hall::floor, along});
            };
            place(world, body, door(7.05, 6.4));
            walk(world, body, door(7.05, 11.3));
            walk(world, body, point(hall::window_room));
            walk(world, body, door(9.65, 11.3));
            walk(world, body, door(9.65, 6.4));
            walk(world, body, door(9.65, 11.3));
            walk(world, body, door(7.05, 11.3));
            walk(world, body, door(7.05, 6.4));
            check(!world.visible_at(point({8.35, 1.6, 6.6}), point({8.35, 1.6, 9.6})),
                  "the central pier physically separates the two Moonwood openings");
        } else {
            place(world, body, point({8.35, hall::floor, 6.4}));
            walk(world, body, point(hall::window_room));
            walk(world, body, point({8.35, hall::floor, 6.4}));
        }
        check(!world.visible_at(point({0., 1.7, 13.}), point({8.35, 1.7, 13.})),
              "a full wall separates the window room from the tunnel");
        check(!world.visible_at(point({13.65, 1.88, 11.55}), point({15.47, 1.88, 11.55})),
              "the glass closes the window against attacks");

        place(world, body, start);
        for (const auto site : lobby_route)
            walk(world, body, point(site));
        walk(world, body, point(hall::connector_door));
        walk(world, body, point({8.35, hall::connector_floor, 13.7}));
        walk(world, body, field.balconies[team]);
        check(space.height(world.inspect(body)->position) > bases[team].hall.height + 3.7 &&
                  !world.supported(point({8.35, hall::connector_floor, hall::balcony_edge - 1.}), .58),
              "the connector reaches a balcony with a shallow overhang");
        walk(world, body, point({8.35, hall::floor, 1.6}));
        check(space.height(world.inspect(body)->position) < bases[team].hall.height + .65,
              "the open balcony drops directly into the flag court");

        const auto roof = roof_approach(team);
        place(world, body, field.roof_point(team, 0));
        double outside = 0.;
        for (std::size_t leg = 0; leg + 1 < roof.size(); ++leg)
            outside += walk(world, body, field.roof_point(team, leg));
        outside += walk(world, body, point(hall::roof_entry));
        outside += walk(world, body, field.roofs[team]);
        std::cout << "Team " << team << " exterior roof path walked " << outside << " m\n";
        walk(world, body, point(hall::roof_entry));
        for (std::size_t leg = roof.size() - 1; leg-- > 0;)
            walk(world, body, field.roof_point(team, leg));
        place(world, body, point({8.35, hall::roof_floor, 10.5}));
        // Brake before the narrower edge so the drop ends on the balcony.
        walk(world, body, point({8.35, hall::connector_floor, 7.6}), .32, .46);
        world.player_intent({});
        for (int tick = 0; tick < 10; ++tick)
            world.step();
        const auto [across, rise, along] = field.hall_coordinates(team, world.inspect(body)->position);
        std::cout << "Team " << team << " roof drop settled at " << across << ", " << rise << ", " << along << '\n';
        check(std::abs(rise - hall::connector_floor) < .08 && across > 5.4 && along >= hall::balcony_edge &&
                  !world.inspect(body)->airborne,
              "the exterior roof drops to the lower balcony");
        world.end_player_session();
        check(world.withdraw_actor(body), "remove the route fixture from the previous base");
        world.step();
    }
}

void test_buried_tunnels(const Catalog &catalog, const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    World world(catalog, terrain, false, 2, std::span(field.props), false);
    for (int team = 0; team < team_count; ++team) {
        const auto route = tunnel_floor_route(team);
        double minimum_cover = std::numeric_limits<double>::infinity();
        double minimum_solid_cap = std::numeric_limits<double>::infinity();
        int samples = 0;
        for (std::size_t leg = 1; leg < route.size(); ++leg) {
            const auto a = route[leg - 1].native(space), b = route[leg].native(space);
            const int panels = std::max(1, static_cast<int>(std::ceil(space.dist(a, b) / 3.)));
            for (int i = 0; i <= panels; ++i) {
                const auto desired = space.interpolate(a, b, double(i) / panels);
                const auto coordinates = space.fermi(desired);
                const auto mouth = approach(team, Lane::Tunnel)[tunnel_mouth_legs[team]];
                if (std::abs(coordinates[1]) > 247. || std::abs(coordinates[1] - mouth.north) < 12.)
                    continue;
                const auto floor = world.walking_surface(desired, desired, .58);
                check(floor && space.dist(*floor, desired) < .35, "buried centerline has a native lower floor");
                const auto eye = space.offset(*floor, 0., 1.6, 0.);
                const auto top = terrain.surface(eye);
                const double cover = space.height(top) - space.height(eye);
                minimum_cover = std::min(minimum_cover, cover);
                const bool clear = !terrain.solid_at(eye) && terrain.body_clear(*floor, 1.65);
                const bool covered = terrain.underground(eye) && terrain.terrain_overhead(eye) &&
                                     !terrain.ground_hole(top);
                if (!clear || !covered || cover < 3.)
                    std::cerr << "Tunnel cover " << team << " at " << coordinates[0] << ',' << coordinates[1]
                              << " clear=" << clear << " covered=" << covered << " earth=" << cover << '\n';
                check(clear && covered && cover > 3., "the full tunnel runs in clear air beneath intact earth");
                check(terrain.solid_at(space.lift(space.ground(top), space.height(top) - .2)),
                      "the overburden is simulation-owned solid terrain");
                double low = space.height(eye), high = space.height(top) - .0001;
                for (int step = 0; step < 20; ++step) {
                    const double middle = (low + high) * .5;
                    if (terrain.solid_at(space.lift(space.ground(eye), middle)))
                        high = middle;
                    else
                        low = middle;
                }
                minimum_solid_cap = std::min(minimum_solid_cap, space.height(top) - high);
                check(!world.visible_at(eye, space.lift(space.ground(top), space.height(top) + 2.)),
                      "the hill blocks the shared native sight/projectile path from below");
                ++samples;
            }
        }
        check(samples > 25, "both complete buried routes have dense coverage checks");
        check(minimum_solid_cap > 1., "a solid earth cap separates the tunnel air from the surface");
        std::cout << "Team " << team << " buried samples " << samples << ", minimum surface over eye "
                  << minimum_cover << " m, solid cap " << minimum_solid_cap << " m\n";
        const auto pickup_eye = space.offset(field.pickups[team], 0., 1.4, 0.);
        check(terrain.underground(pickup_eye) && terrain.terrain_overhead(pickup_eye) &&
                  !terrain.solid_at(pickup_eye), "the recessed speed chamber is underground too");
    }
    int crossings = 0;
    for (const auto &prop : field.props)
        if (prop.name == "Ramp above the tunnel") {
            for (const double across : {-3., 0., 3.})
                for (const double along : {-11.4, -6., 0., 6., 11.4}) {
                    const auto deck = space.offset(prop.position, across, 0., along, prop.yaw);
                    check(space.height(terrain.surface(deck)) < space.height(deck) - .06,
                          "the continuous hill stays below the whole native upper paving plane");
                    const auto floor = world.walking_surface(deck, deck, .58);
                    check(floor && space.dist(*floor, deck) < .08,
                          "upper paving remains a separate usable native support");
                }
            ++crossings;
        }
    check(crossings == team_count, "both upper crossings retain dense deck coverage");
}

void test_upper_perimeter(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    constexpr std::array loop{HallSite{-18.1,8.,17.5}, HallSite{-18.1,8.,1.0}, HallSite{-13.,8.,-1.0},
                              HallSite{-13.,8.,-7.0}, HallSite{-11.5,8.,-12.0}, HallSite{11.8,8.,-12.0},
                              HallSite{13.1,8.,-6.0}, HallSite{13.1,8.,6.0}, HallSite{13.1,8.,17.5},
                              HallSite{7.,8.,18.0}};
    for (int team = 0; team < team_count; ++team) {
        const auto start = field.hall_point(team, loop.front());
        const auto actor = world.spawn(roles[0], team, start, bases[team].yaw);
        check(actor && world.possess(actor), "possess a soldier on the upper perimeter");
        double length = 0.;
        for (const auto point : loop)
            length += walk(world, actor, field.hall_point(team, point));
        for (auto point = loop.rbegin(); point != loop.rend(); ++point)
            length += walk(world, actor, field.hall_point(team, *point));
        std::cout << "Team " << team << " upper perimeter bidirectional walk " << length << " m\n";
        if (team == 1)
            check(!world.visible_at(field.hall_point(team, -23.25, 9.2, 2.25),
                                    field.hall_point(team, -24.7, 9.2, 2.25)),
                  "the Ember roof-edge screen supplies physical sightline cover");
        world.end_player_session();
        check(world.withdraw_actor(actor), "clear upper perimeter fixture");
        world.step();
    }
}

void test_landing_edges(const Catalog &catalog, const Battlefield &field) {
    // A flag runner evading across the Ember landing once fell into a slot
    // between the last paving slab and the excavated wall, below both floors.
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = field.terrain.space();
    for (int team : {1, 0}) {
        const auto start = field.roof_point(team, 1);
        const auto actor = world.spawn(roles[1], team, start, 0.);
        check(actor && world.possess(actor), "possess an archer on the tunnel landing");
        check(world.set_value(actor, Value::MoveSpeed, run_speed), "use the flag runner's pace");
        for (double side : {1., -1.}) {
            place(world, actor, start);
            const auto here = world.inspect(actor)->position;
            double low = space.height(here), across = 0.;
            for (unsigned tick = 0; tick < seconds(2); ++tick) {
                if (tick == 10)
                    check(world.jump(actor), "jump toward the side of the tunnel opening");
                world.player_intent({.north = tick < 28 ? side : 0., .target = {}});
                world.step();
                const auto p = world.inspect(actor)->position;
                low = std::min(low, space.height(p));
                across = std::max(across, space.dist(space.ground(here), space.ground(p)));
            }
            const auto end = space.fermi(world.inspect(actor)->position);
            std::cout << "Landing " << team << '/' << side << " moved " << across << " m, low " << low
                      << ", ended at " << end[0] << ',' << end[1] << ',' << end[2] << '\n';
            check(across > 2.4 && low > space.height(here) - .6, "no slot beside tunnel landing");
            walk(world, actor, here);
        }
        world.end_player_session();
        check(world.withdraw_actor(actor), "clear tunnel landing fixture");
        world.step();
    }
}

void test_roof_navigation(const Catalog &catalog, const Battlefield &field) {
    test_landing_edges(catalog, field);
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    // This fixture issues native tactical orders directly, rather than asking
    // the installed external policy to choose an order of its own.
    world.set_actor_control_source({});
    world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const auto floor = field.hall_point(team, 0., hall::floor, .3);
        const auto balcony = field.balconies[team];
        const auto roof = field.roofs[team];
        const auto body = world.spawn(roles[0], team, floor, bases[team].yaw);
        check(bool(body), "spawn a native bot on the flag hall floor");
        const auto stair_gate = world.objects()[field.barriers[team][lobby_ramp_barrier]].handle;
        check(!world.move_to(body, balcony), "closed preparation gates block the connector from the flag room");
        world.set_prop_enabled(stair_gate, false);
        for (const auto destination : {balcony, floor}) {
            check(world.set_tactical_order(body, destination, 0., 5., true),
                  "admit the bot's floor-to-deck or deck-to-floor order");
            for (auto tick = 0U; tick < seconds(25) &&
                                 space.dist(world.inspect(body)->position, destination) > .85; ++tick)
                world.step();
            const auto actual = world.inspect(body)->position;
            if (space.dist(actual, destination) > .85) {
                const auto p = space.fermi(actual), goal = space.fermi(destination);
                std::cerr << "Connector order team " << team << " stopped at " << p[0] << ',' << p[1] << ','
                          << p[2] << " toward " << goal[0] << ',' << goal[1] << ',' << goal[2] << '\n';
                throw std::runtime_error("Native bot could not navigate between flag hall floors");
            }
        }
        world.set_prop_enabled(stair_gate, true);
        place(world, body, field.roof_point(team, 0));
        check(world.set_value(body, Value::MoveSpeed, run_speed), "use the battleground run speed");
        check(world.set_tactical_order(body, roof, 0., 5., true), "order a bot to the exterior roof landing");
        bool passed_branch = false;
        for (auto tick = 0U; tick < seconds(50) && space.dist(world.inspect(body)->position, roof) > .85;
             ++tick) {
            world.step();
            const auto p = space.fermi(world.inspect(body)->position);
            passed_branch |= std::abs(p[0]) > 14. && std::abs(p[1]) < 235. && std::abs(p[1]) > 205.;
        }
        if (!passed_branch || space.dist(world.inspect(body)->position, roof) > .85) {
            const auto p = space.fermi(world.inspect(body)->position);
            std::cerr << "Roof order team " << team << " stopped at " << p[0] << ',' << p[1] << ',' << p[2]
                      << " after passing the bend: " << passed_branch << '\n';
            for (const auto &failure : world.path_failure_details()) {
                const auto a = space.fermi(failure.from), b = space.fermi(failure.requested);
                std::cerr << "Roof route detail: " << failure.reason << " from " << a[0] << ',' << a[1] << ',' << a[2]
                          << " to " << b[0] << ',' << b[1] << ',' << b[2] << '\n';
            }
            std::cerr << "Roof search paths " << world.stats().paths << ", failures " << world.stats().path_failures << '\n';
            for (std::size_t leg = 0; leg < roof_approach(team).size(); ++leg) {
                const auto p = field.roof_point(team, leg);
                const auto q = space.fermi(p);
                std::cerr << "Roof leg " << leg << ' ' << q[0] << ',' << q[1] << ',' << q[2]
                          << " supported " << world.supported(p, .58) << " earth "
                          << space.height(field.terrain.surface(space.ground(p))) << '\n';
            }
            throw std::runtime_error("Native bot could not use the tunnel branch with the hall gates closed");
        }
        world.withdraw_actor(body);
        world.step();
    }
}

void test_tunnel_navigation(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    // Keep the explicitly issued native orders under test fixture control.
    world.set_actor_control_source({});
    world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const auto hall = field.hall_point(team, 0., hall::floor, -5.);
        const auto outside = field.approach_point(team, Lane::Tunnel, tunnel_mouth_legs[team] + 1);
        const auto body = world.spawn(roles[0], team, hall, bases[team].yaw);
        check(bool(body), "spawn a bot for the complete buried passage");
        check(world.set_value(body, Value::MoveSpeed, run_speed), "use native battleground run speed");
        world.set_prop_enabled(world.objects()[field.barriers[team][0]].handle, false);
        for (const auto goal : {outside, hall}) {
            check(world.set_tactical_order(body, goal, 0., 5., true), "admit a full tunnel traversal order");
            bool buried = false;
            for (auto tick = 0U; tick < seconds(65) && space.dist(world.inspect(body)->position, goal) > .85;
                 ++tick) {
                world.step();
                const auto p = world.inspect(body)->position;
                const auto uv = space.fermi(p);
                buried |= std::abs(uv[1]) < 235. && std::abs(uv[1]) > 165. &&
                          field.terrain.underground(space.offset(p, 0., 1.6, 0.));
            }
            if (!buried || space.dist(world.inspect(body)->position, goal) > .85) {
                const auto p = space.fermi(world.inspect(body)->position), target = space.fermi(goal);
                std::cerr << "Buried bot team " << team << " at " << p[0] << ',' << p[1] << ',' << p[2]
                          << " toward " << target[0] << ',' << target[1] << ',' << target[2]
                          << " entered lower passage " << buried << '\n';
                throw std::runtime_error("Native bot could not traverse the complete buried tunnel");
            }
        }
        std::cout << "Team " << team << " bot traversed the complete buried tunnel in both directions\n";
        check(world.withdraw_actor(body), "clear the previous tunnel bot");
        world.step();
    }
}

void test_exit_bend(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog,field);
    auto &world=match.world();
    const auto &h=field.terrain.space();
    // Two independent respawns stopped on the inside of the northern bend.
    // Cross their exact lateral lines on foot, including the return trip.
    for (double west : {79.936, 81.096, 83., 86.}) {
        for (int direction : {-1,1}) {
            const double start=direction>0 ? 137.5 : 141.;
            auto previous=field.surface(west,start);
            for (int step=1;step<=70;++step) {
                const auto point=field.surface(west,start+direction*.05*step);
                const auto floor=world.walking_surface(point,previous,.58);
                if (!floor || !world.supported(*floor,.58) || h.dist(*floor,point)>=.01 ||
                    std::abs(h.height(*floor)-h.height(previous))>=.05) {
                    std::cerr<<"Exit bend "<<west<<", "<<start+direction*.05*step<<" m, elevation "
                             <<h.height(previous)<<" -> "<<h.height(point)<<", walkable "<<field.terrain.legal(point)<<'\n';
                    check(false,"continuous walking support across the northern graveyard exit bend");
                }
                previous=*floor;
            }
        }
    }
}

void test_graveyard_wave_traffic(const Catalog &catalog, const Battlefield &field, bool native_fallback = false) {
    Match match(catalog, field);
    auto &world = match.world();
    // The explicit fallback variant diagnoses native routes separately from
    // the default external policy. The full fixture retains the default.
    if (native_fallback)
        world.set_actor_control_source({});
    world.ai = false;
    match.watch();
    check(!world.controller_match(world.actors().front()).active, "the warmup stays inactive for scripted pilots");
    run(match, battleground_preparation_ticks);
    world.combat = false;
    check(world.controller_match(world.actors().front()).active, "the battle stays active when damage is disabled");
    const auto first_wave = world.actors();
    for (const auto body : first_wave)
        check(world.kill(body), "defeat the entire roster for a full simultaneous wave");
    run(match, wave_time);
    check(match.stats().respawns == team_count * roster_size, "all twenty bodies rejoin at their yards");
    const auto replacement_wave = world.actors();
    world.ai = true;
    const auto &space = field.terrain.space();
    const auto *trace = std::getenv("CURVED_WAVE_TRACE");
    for (int half = 1; half <= 74; ++half) {
        run(match, seconds(1) / 2);
        if (trace) for (const auto body : replacement_wave) {
            if ((body.ref & 0xffffffffu) != std::strtoul(trace, nullptr, 10)) continue;
            const auto &a = *world.inspect(body);
            const auto coord = [&](const auto &v) {
                const auto xyz = space.fermi(v);
                std::cout << ' ' << xyz[0] << ',' << xyz[1] << ',' << xyz[2];
            };
            const auto *command = world.actor_controls(body);
            std::cout << "Trace " << half * .5;
            coord(a.position);
            std::cout << " route " << a.waypoint << '/' << a.route.size() << " move " << a.moving
                      << " mount " << a.mount.riding() << " failure " << a.path_failed
                      << " waiting " << a.awaiting_route << " command " << (command ? int(command->movement) : -1);
            if (command && command->destination) coord(*command->destination);
            std::cout << " goal";
            coord(a.move_goal);
            if (a.path_request) { std::cout << " requested"; coord(*a.path_request); }
            if (a.waypoint < a.route.size()) {
                const auto id = a.route[a.waypoint];
                std::cout << " next " << id;
                if (static_cast<std::size_t>(id) < field.terrain.nodes().size()) {
                    const auto toward = field.terrain.nodes()[id].point;
                    coord(toward);
                    const auto p = space.ground(a.position), q = space.ground(toward);
                    const auto distance = space.dist(p,q);
                    int illegal = 0;
                    for (double d = 0; d < distance; d += .04)
                        illegal += !field.terrain.legal(space.interpolate(p,q,d/distance));
                    std::cout << " illegal " << illegal;
                }
            }
            std::cout << " blocked " << a.blocked_at << " traffic " << a.traffic_until << '\n';
        }
    }
    std::array<unsigned, team_count> downrange{}, homeward{};
    for (const auto body : replacement_wave) {
        const auto &actor = *world.inspect(body);
        const auto p = space.fermi(actor.position);
        // Keep the team's orientation when a mounted runner crosses the
        // centre. Reaching the enemy yard is still forward progress.
        const auto yard = bases[actor.faction].yard.north;
        const auto advance = (yard - p[1]) * (yard < 0. ? -1. : 1.);
        if (advance > 30.)
            ++downrange[actor.faction];
        else if (advance < -30.)
            ++homeward[actor.faction];
        else {
            std::cerr << "Wave straggler team " << actor.faction << " at " << p[0] << ',' << p[1] << ','
                      << p[2];
            if (const auto report = world.actor_control_report(body))
                std::cerr << " " << report->policy << " " << report->reason << " " << report->error;
            std::cerr << " serial " << (body.ref & 0xffffffffu) << " failed " << actor.path_failed
                      << " moving " << actor.moving << " mount " << actor.mount.traveling()
                      << " floor " << world.supported(actor.position, world.catalog().units.at(actor.base).radius);
            for (const auto &e : world.path_failure_details())
                if (e.actor == body.ref) std::cerr << " " << e.reason << "@" << e.tick;
            if (actor.tactical_order) {
                const auto goal = space.fermi(actor.tactical_order->destination);
                std::cerr << " heading to " << goal[0] << ',' << goal[1] << ',' << goal[2];
            }
            std::cerr << " route " << actor.waypoint << '/' << actor.route.size() << '\n';
        }
    }
    std::cout << "Wave toward midfield " << downrange[0] << '-' << downrange[1]
              << ", toward the flag halls " << homeward[0] << '-' << homeward[1] << '\n';
    check(downrange[0] >= 8 && downrange[1] >= 8 && homeward[0] == 2 && homeward[1] == 2,
          "both waves disperse and both pairs of guards head back to their halls");
}

void test_bot_flag_recovery(const Catalog &catalog, const Battlefield &field) {
    for (int team = 0; team < team_count; ++team) {
        Match match(catalog, field);
        auto &world = match.world();
        world.ai = false;
        check(match.join(team, 0), "possess the opposing flag runner");
        const auto runner = world.possessed();
        const int defending = 1 - team;
        const auto roster = world.actors();
        const auto rescuer = *std::find_if(roster.begin(), roster.end(), [&](Handle h) {
            return world.inspect(h)->faction == defending && world.inspect(h)->base == roles[0];
        });
        run(match, battleground_preparation_ticks);
        world.combat = false;
        const auto flag_room = field.hall_point(defending, 0., .17, -9.75);
        place(world, runner, flag_room);
        check(match.interact(runner), "take the flag before testing bot recovery");
        place(world, runner, field.balconies[defending]);
        match.step();
        check(match.interact(runner) && match.flags()[defending].state == FlagState::Dropped,
              "drop the flag above the hall");
        check(!match.interact(runner), "the runner cannot immediately reclaim it");
        place(world, runner, field.hall_point(defending, -4.5, .17, -7.5));
        place(world, rescuer, field.hall_point(defending, 8.35, hall::connector_floor, 7.2));
        for (const auto body : roster)
            if (body != rescuer && body != runner)
                world.set_ai(body, false);
        world.ai = true;
        run(match, seconds(1));
        check(match.flags()[defending].state == FlagState::Home && match.stats().returns == 1,
              "the defending bot returns its dropped flag from the balcony");
    }
}

void test_rules(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    check(world.factions()[0].alive == roster_size && world.factions()[1].alive == roster_size,
          "10 vs 10 roster");
    check(match.join(0, 0), "join Moonwood by role");
    const auto blue = world.possessed();
    const auto actors = world.actors();
    const auto red = *std::find_if(actors.begin(), actors.end(),
                                   [&](Handle actor) { return world.inspect(actor)->faction == 1; });
    check(match.phase() == Phase::Preparation && !match.interact(blue), "flags start after preparation");
    check(world.objects()[field.barriers[0][0]].enabled, "tunnel begins closed");
    run(match, battleground_preparation_ticks);
    check(match.phase() == Phase::Battle && !world.objects()[field.barriers[0][0]].enabled, "gates open");
    check(!match.interact(blue), "reject out-of-range interaction");
    check(!match.interact_object(blue, autonomous_object_id(AutonomousKind::Flag, 2)),
          "chosen flag interactions retain native reach validation");
    world.combat = false;

    const auto blue_home = field.hall_point(0, 0., .17, -9.75);
    const auto red_home = field.hall_point(1, 0., .17, -9.75);
    place(world, blue, red_home);
    check(world.set_player_noclip(true) && !match.interact(blue) && world.set_player_noclip(false),
          "noclip cannot take a flag");
    check(world.jump(blue), "jump beside the enemy flag");
    match.step();
    check(world.inspect(blue)->airborne && !match.interact(blue), "airborne actors cannot take a flag");
    for (unsigned i = 0; i < seconds(3) && world.inspect(blue)->airborne; ++i)
        match.step();
    check(!match.interact_object(blue, autonomous_object_id(AutonomousKind::Flag, 1)) &&
              match.flags()[1].state == FlagState::Home,
          "choosing an unavailable friendly flag cannot take the nearby enemy flag");
    check(match.interact_object(blue, autonomous_object_id(AutonomousKind::Flag, 2)) && match.flags()[1].carrier == blue,
          "chosen enemy flag uses the native take rule");
    check(!match.interact_object(blue, autonomous_object_id(AutonomousKind::Flag, 999)) &&
              match.flags()[1].carrier == blue,
          "unknown chosen flag cannot drop the carried flag");
    check(match.interact_object(blue, autonomous_object_id(AutonomousKind::Flag, 2)) &&
              match.flags()[1].state == FlagState::Dropped, "chosen carried flag uses voluntary hand-off");
    check(!match.interact(blue), "former carrier cannot immediately re-pick");
    place(world, red, field.hall_point(1, 2., .17, -9.75));
    check(match.interact(red) && match.flags()[1].state == FlagState::Home, "teammate returns dropped flag");

    place(world, blue, field.pickups[0]);
    match.step();
    check(!match.supply_available(0) && world.inspect(blue)->values.effective(Value::MoveSpeed) > 12.,
          "tunnel speed pickup affects the actor");
    place(world, blue, red_home);
    check(match.interact(blue), "steal reset flag");
    place(world, red, blue_home);
    check(match.interact(red), "both flags can be carried");
    place(world, blue, field.hall_point(0, 2., .17, -10.));
    match.step();
    check(match.scores()[0] == 0, "cannot score while own flag is away");
    check(world.kill(red), "kill carrying actor");
    match.step();
    check(match.flags()[0].state == FlagState::Dropped, "carrier death drops the flag");
    run(match, flag_return_time + 1);
    check(match.scores()[0] == 1 && match.stats().automatic_returns == 1,
          "automatic return enables the waiting carrier to score");
    check(match.flags()[1].state == FlagState::Resetting, "both flags reset after scoring");
    run(match, flag_reset_time);
    check(match.flags()[1].state == FlagState::Home, "both flags are back after twelve seconds");
    run(match, seconds(5));
    check(match.stats().respawns == 1 && world.factions()[1].alive == roster_size, "graveyard respawn wave");

    for (int cap = 2; cap <= default_captures_to_win; ++cap) {
        place(world, blue, red_home);
        check(match.interact(blue), "take enemy flag again");
        place(world, blue, blue_home);
        match.step();
        check(match.scores()[0] == cap, "score increases exactly once per capture");
        if (cap != default_captures_to_win)
            run(match, flag_reset_time);
    }
    check(match.phase() == Phase::Complete && match.winner() == 0, "first to three wins");
}

void test_flag_rewards(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &assets) {
    combat_ai::Learner learner(combat_ai::load_profiles(assets / "core/combat_ai.lua"), {});
    learner.mode(combat_ai::Mode::Learn);
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    world.attach_combat_ai(&learner);
    match.watch();
    run(match, battleground_preparation_ticks);
    world.combat = false;

    const auto bodies = world.actors();
    const auto runner = *std::find_if(bodies.begin(), bodies.end(),
                                     [&](Handle body) { return world.inspect(body)->faction == 0; });
    const auto observe_runner = [&] {
        combat_ai::Sample sample;
        sample.actor = runner.ref;
        sample.engaged = true;
        check(learner.profile(world.inspect(runner)->base, sample.input.model) != nullptr,
              "the flag runner has a learned combat profile");
        learner.tick(world.stats().ticks, std::span(&sample, 1));
        check(learner.last_choice(runner.ref) && learner.last_choice(runner.ref)->credit,
              "the flag runner has an admitted learning decision");
    };
    place(world, runner, field.hall_point(1, 0., .17, -9.75));
    observe_runner();
    check(match.interact(runner) && match.flags()[1].carrier_credit && learner.stats().objective_rewards == 1,
          "a new flag run earns one pickup reward and retains the decision");
    check(match.interact(runner) && match.flags()[1].state == FlagState::Dropped, "stage a flag drop");
    learner.interrupt(runner.ref);
    run(match, seconds(1));
    observe_runner();
    check(match.interact(runner) && match.flags()[1].carrier_credit && learner.stats().objective_rewards == 1,
          "recovering the same flag run retains the new carrier decision without awarding a second pickup");
    learner.interrupt(runner.ref);
    place(world, runner, field.hall_point(0, 0., .17, -9.75));
    match.step();
    check(match.scores()[0] == 1 && !learner.last_choice(runner.ref) && learner.stats().objective_rewards == 2,
          "scoring rewards the retained carrier decision after its normal combat episode ends");
}

void test_autonomous_flag_orders(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &assets) {
    combat_ai::LearnerOptions options;
    options.weights = combat_ai::WeightSet::AutonomousComplex;
    combat_ai::Learner learner(combat_ai::load_profiles(assets / "core/combat_ai.lua"), {},
                               std::make_unique<UnavailableAutonomousCompute>(), options);
    learner.mode(combat_ai::Mode::Frozen);
    Match match(catalog, field);
    auto &world = match.world();
    // Exercise the native fallback specifically: an installed external policy
    // owns ordinary squad actors after the autonomous learner is detached.
    world.set_actor_control_source({});
    world.attach_combat_ai(&learner);
    match.watch();
    run(match, battleground_preparation_ticks);
    world.combat = false;
    const auto bodies = world.actors();
    const auto runner = *std::find_if(bodies.begin(), bodies.end(), [&](Handle h) { return world.inspect(h)->faction == 0; });
    for (const auto body : bodies) if (body != runner) world.set_ai(body, false);
    place(world, runner, field.hall_point(1, 0., .17, -9.75));
    const auto preparation_order = world.inspect(runner)->tactical_order;
    check(world.autonomous_policy(runner), "only the new weight family owns autonomous Gulch controls");
    world.combat = true;
    run(match, 12);
    check(match.flags()[1].state == FlagState::Home && match.stats().takes == 0,
          "missing autonomous decisions do not invoke scripted flag take or runner orders");
    check(!world.inspect(runner)->tactical_order || (preparation_order &&
              field.terrain.space().dist(world.inspect(runner)->tactical_order->destination, preparation_order->destination) < .1),
          "autonomous Gulch actor has no adapter-chosen flag route");
    world.combat = false;
    world.attach_combat_ai(nullptr);
    run(match, 12);
    check(match.flags()[1].carrier == runner && match.stats().takes == 1,
          "legacy scripted flag pickup resumes when the new model is detached");
}

void test_autonomous_flag_scene(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    match.watch();
    run(match, battleground_preparation_ticks);
    world.combat = false;
    const auto bodies = world.actors();
    const auto observer = *std::find_if(bodies.begin(), bodies.end(), [&](Handle h) { return world.inspect(h)->faction == 0; });
    const auto carrier = *std::find_if(bodies.begin(), bodies.end(), [&](Handle h) { return world.inspect(h)->faction == 1; });
    place(world, carrier, field.hall_point(0, 0., .17, -9.75));
    check(match.interact_object(carrier, autonomous_object_id(AutonomousKind::Flag, 1)), "stage the hostile flag carrier");
    place(world, carrier, field.surface(0., 0.));
    place(world, observer, field.hall_point(1, 0., .17, -9.75));
    match.step();
    combat_ai::Sample hidden;
    world.autonomous_objectives(hidden, observer, observer);
    const auto *scene = world.autonomous_scene(observer);
    check(scene != nullptr, "Gulch supplies the production autonomous object scene");
    const auto flag = std::ranges::find_if(scene->objects, [](const auto &entry) {
        return entry.object.id == autonomous_object_id(AutonomousKind::Flag, 1);
    });
    check(flag != scene->objects.end() && flag->object.carried &&
              field.terrain.space().dist(flag->object.point, field.flags[0]) < .01,
          "public stolen-flag state retains the known stand rather than revealing a hidden carrier position");
    const auto carrier_id = autonomous_object_id(AutonomousKind::Carrier, carrier.ref);
    check(std::ranges::none_of(scene->objects, [&](const auto &entry) { return entry.object.id == carrier_id; }),
          "an unseen hostile flag carrier has no live objective row");
    place(world, observer, field.surface(0., 6.));
    run(match, 9);
    combat_ai::Sample seen;
    world.autonomous_objectives(seen, observer, observer);
    scene = world.autonomous_scene(observer);
    const auto visible = std::ranges::find_if(scene->objects, [&](const auto &entry) { return entry.object.id == carrier_id; });
    check(visible != scene->objects.end() && visible->visible && visible->state_known,
          "physical sight admits the hostile flag carrier independently of public flag state");
    const auto last_seen = visible->object.point;
    place(world, carrier, field.hall_point(1, 0., .17, -9.75));
    run(match, 9);
    combat_ai::Sample aged;
    world.autonomous_objectives(aged, observer, observer);
    scene = world.autonomous_scene(observer);
    const auto memory = std::ranges::find_if(scene->objects, [&](const auto &entry) { return entry.object.id == carrier_id; });
    check(memory != scene->objects.end() && !memory->visible &&
              field.terrain.space().dist(memory->object.point, last_seen) < .01,
          "lost carrier contact retains only its aged observed position");
}

void test_flag_observation_goal(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    // CombatDuty objectives below are produced by the native fallback, not by
    // an independently installed external actor-control policy.
    world.set_actor_control_source({});
    world.ai = world.combat = false;
    match.watch();
    run(match, battleground_preparation_ticks);
    std::array<std::vector<Handle>, team_count> teams;
    for (const auto body : world.actors()) {
        teams[world.inspect(body)->faction].push_back(body);
        check(world.set_ai(body, false), "hold the fixture's flag runners in place");
    }
    const auto bot = teams[0].front();
    const auto raider = teams[1].front();
    const auto allied_runner = teams[0][1];
    const auto drop = field.surface(0., 0.);
    const auto near_drop = field.surface(0., 8.);
    const auto drop_flag = [&](Handle runner, int owner) {
        place(world, runner, field.hall_point(owner, 0., .17, -9.75));
        check(match.interact(runner), "take the flag for the observation fixture");
        place(world, runner, drop);
        match.step();
        check(match.interact(runner) && match.flags()[owner].state == FlagState::Dropped,
              "drop the flag in the observation fixture");
    };
    const auto observe_goal = [&](int owner, CombatDuty duty) {
        place(world, bot, near_drop);
        check(world.set_ai(bot, true), "enable the bot that receives the flag objective");
        world.ai = true;
        match.step();
        const auto &goal = world.inspect(bot)->combat_objective;
        const auto &flag = match.flags()[owner];
        check(goal.duty == duty && goal.owner == owner && goal.deadline == flag.ready_at &&
                  field.terrain.space().dist(goal.point, flag.point) < .01,
              "the combat objective did not describe the flag at the bot's route destination");
        world.ai = false;
        check(world.set_ai(bot, false), "hold the bot before staging the next flag objective");
    };

    drop_flag(raider, 0);
    place(world, raider, field.surface(-8., 0.));
    observe_goal(0, CombatDuty::Recover);
    place(world, bot, match.flags()[0].point);
    check(match.interact(bot), "return the friendly flag before the enemy flag case");
    place(world, bot, near_drop);
    drop_flag(allied_runner, 1);
    observe_goal(1, CombatDuty::Assault);
}

void test_score_settings(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    check(match.captures_to_win() == default_captures_to_win &&
              !match.set_captures(-1, 1) && !match.set_captures(0, -1) &&
              !match.set_captures_to_win(-2) && !match.set_captures_to_win(0),
          "capture settings reject invalid teams, counts and limits");
    check(match.set_captures(0, 5) && match.set_captures(1, 5) &&
              match.set_captures_to_win(unlimited_captures),
          "configure starting scores and an unlimited target");
    check(match.phase() == Phase::Deployment && match.join(0, 0),
          "pre-set scores do not end deployment");
    run(match, battleground_preparation_ticks);
    world.combat = false;
    const auto blue = world.possessed();
    place(world, blue, field.hall_point(1, 0., .17, -9.75));
    check(match.interact(blue), "steal a flag above the default score cap");
    place(world, blue, field.hall_point(0, 0., .17, -9.75));
    match.step();
    check(match.phase() == Phase::Battle && match.scores()[0] == 6 && match.winner() == -1 &&
              match.flags()[0].state == FlagState::Resetting,
          "unlimited captures still score and cycle both flags");
    check(match.set_captures_to_win(6) && match.phase() == Phase::Complete && match.winner() == 0,
          "setting a reachable limit immediately recognizes the leader");
    check(match.set_captures(1, 6) && match.phase() == Phase::Battle && match.winner() == -1 && !world.combat,
          "tied high scores resume play and restore the combat setting");
    check(match.set_captures(1, 7) && match.phase() == Phase::Complete && match.winner() == 1 &&
              match.set_captures_to_win(unlimited_captures) && match.phase() == Phase::Battle,
          "either team can win and unlimited mode can resume a finished match");
    run(match, flag_reset_time);
    check(match.flags()[1].state == FlagState::Home, "the original flag reset completes after resuming");
    check(match.set_captures(0, std::numeric_limits<int>::max()), "largest native capture counter is admitted");
    place(world, blue, field.hall_point(1, 0., .17, -9.75));
    check(match.interact(blue), "take flag with a full capture counter");
    place(world, blue, field.hall_point(0, 0., .17, -9.75));
    match.step();
    check(match.scores()[0] == std::numeric_limits<int>::max() && match.phase() == Phase::Battle,
          "unlimited scoreboard saturates safely");
}

void test_return_tick_and_respawn(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const int enemy = 1 - team;
        Match match(catalog, field);
        auto &world = match.world();
        world.ai = false;
        check(match.join(team, 0), "possess the carrier for either team");
        const auto carrier = world.possessed();
        const auto roster = world.actors();
        const auto thief = *std::find_if(roster.begin(), roster.end(),
                                         [&](Handle h) { return world.inspect(h)->faction == enemy; });
        run(match, battleground_preparation_ticks);
        world.combat = false;
        place(world, carrier, field.hall_point(enemy, 0., .17, -9.75));
        check(match.interact(carrier), "take the enemy flag");
        place(world, thief, field.hall_point(team, 0., .17, -9.75));
        check(match.interact(thief), "steal the other team's flag");
        place(world, carrier, field.hall_point(team, 2.4, .17, -9.75));
        check(world.kill(thief), "kill the opposite carrier");
        match.step();
        run(match, flag_return_time - 1);
        check(match.scores()[team] == 0 && match.flags()[team].state == FlagState::Dropped,
              "a capture waits for the full flag return timer");
        match.step();
        check(match.scores()[team] == 1 && match.stats().automatic_returns == 1,
              "both teams can score on the exact tick their own flag returns");
        run(match, flag_reset_time - 1);
        check(match.flags()[team].state == FlagState::Resetting, "keep flags away for the full reset");
        match.step();
        check(match.flags()[team].state == FlagState::Home && match.flags()[enemy].state == FlagState::Home,
              "the two flags reappear together");

        place(world, carrier, field.hall_point(enemy, 0., .17, -9.75));
        check(match.interact(carrier) && world.kill(carrier), "defeat the possessed carrier");
        match.step();
        check(!world.possessed() && match.player_team() == team && match.respawn_remaining() > 0. &&
                  match.flags()[enemy].state == FlagState::Dropped,
              "the player waits for their team's wave and drops the carried flag");
        const auto respawn_ticks = static_cast<Tick>(std::llround(match.respawn_remaining() / limits::step));
        run(match, respawn_ticks - 1);
        check(!world.possessed(), "possession waits for the native wave");
        match.step();
        const auto *replacement = world.inspect(world.possessed());
        check(replacement && replacement->handle != carrier && replacement->faction == team &&
                  replacement->base == roles[0] && space.dist(replacement->position, field.yards[team]) < 7. &&
                  match.stats().possession_transfers == 1,
              "the player returns in their original class at the correct graveyard");
        // Independent pinned reference witnesses guard the named owner and
        // physical resurrection outcome, not just agreement with field.yards.
        constexpr std::array client_yards{Site{81.951, 168.662, 25.924}, Site{-63.126, -158.879, 26.149}};
        check(space.dist(replacement->position, client_yards[team].native(space)) < 7.,
              "the player's native resurrection is at its faction's fitted WorldSafeLocs site");
    }
}

void test_supplies(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    check(match.join(0, 2), "join as a mana-using role");
    const auto actor = world.possessed();
    run(match, battleground_preparation_ticks);
    for (std::size_t i = 0; i < supplies.size(); ++i) {
        const auto &site = supplies[i];
        const auto &h = field.terrain.space();
        if (site.type != Supply::Speed) {
            const auto outside =
                field.terrain.surface(h.offset(field.pickups[i], 0., 0., 5.2, bases[site.team].yaw));
            place(world, actor, outside);
            walk(world, actor, field.pickups[i], .95);
        } else {
            const auto entry = speed_room_entries[site.team];
            const auto room = std::ranges::find(field.props, site.team == 0 ? "gulch:moon_speed_room" :
                                                                            "gulch:ember_speed_room",
                                                &PropPlacement::visual);
            check(room != field.props.end(), "the tunnel has a speed chamber");
            const auto local = [&](double across, double rise, double along) {
                return h.offset(room->position, across, rise, along, room->yaw);
            };
            const auto &chamber = world.objects()[static_cast<std::size_t>(room - field.props.begin())];
            const auto pickup = field.pickups[i];
            const auto axes = h.frame(room->position, room->yaw);
            const auto offset = h.log(room->position, pickup);
            check(std::abs(h.dot(offset, axes.north)) < .01 &&
                      std::abs(h.dot(offset, axes.east) + (3.14 + 8.) / 2.) < .01 && world.supported(pickup, .58),
                  "the speed pickup sits at the center of the chamber floor");
            for (const double edge : {-3.45, 3.45})
                for (const double depth : {-3.45, -5.57, -7.6})
                    check(object_body_overlap(chamber, h, local(depth, .05, edge), .3, 1.65),
                          "both side walls are solid from the sill to the back of the speed chamber");
            const auto through_lane = entry.native(h);
            check(h.dist(through_lane, field.pickups[i]) > 4., "the speed pickup sits off the tunnel line");
            place(world, actor, through_lane);
            match.step();
            check(match.supply_available(i), "passing the chamber does not collect the speed pickup");
            walk(world, actor, field.pickups[i], .75);
        }
        if (i == 0) {
            check(world.set_player_noclip(true), "enter inspection movement next to a supply");
            match.step();
            check(match.supply_available(i), "inspection movement does not collect a supply");
            check(world.set_player_noclip(false), "return to walking movement");
        }
        if (site.type == Supply::Restoration)
            check(world.damage_actor(actor, 36., 1), "restoration fixture took damage");
        match.step();
        check(!match.supply_available(i), "the supply is available from native footing");
        const auto &model = world.objects()[field.pickup_models[i]];
        check(!model.enabled && model.colliders.empty() && model.walk_surfaces.empty(),
              "collecting a powerup hides its non-solid visual without creating a walking support");
        const auto &values = world.inspect(actor)->values;
        if (site.type == Supply::Fury)
            check(values.effective(Value::DamageMultiplier) > 1.2 &&
                      values.effective(Value::DamageTakenMultiplier) > 1.08,
                  "fury grants both modifiers");
        if (site.type == Supply::Restoration) {
            const double before = values.health();
            run(match, seconds(2));
            check(values.health() > before + 15., "restoration heals in periodic ticks");
        }
        if (site.type == Supply::Speed)
            walk(world, actor, speed_room_entries[site.team].native(field.terrain.space()));
    }
    place(world, actor, field.hall_point(0, 0., .17, -9.3));
    run(match, seconds(151));
    for (std::size_t i = 0; i < supplies.size(); ++i)
        check(match.supply_available(i) && world.objects()[field.pickup_models[i]].enabled,
              "all six collected powerups reappear after their native cooldowns");
}
void test_small_area_routes(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = field.terrain.space();
    const auto saw = std::ranges::find(field.props, "gulch:ember_saw_recess", &PropPlacement::visual);
    check(saw != field.props.end() && saw->enabled, "the Ember approach has its supported saw recess");
    const auto saw_point = [&](double x, double y, double z) {
        return space.offset(saw->position, x, y, z, saw->yaw);
    };
    for (const auto site : {std::array{5.8, 0.}, std::array{3.4, 0.}, std::array{1.1, 0.},
                            std::array{.5, -2.5}, std::array{.5, 2.35}})
        check(world.supported(saw_point(site[0], .17, site[1]), .58),
              "the saw landing and work bay have native walking supports");
    check(world.visible_at(saw_point(5.6, 1.5, 0.), saw_point(1.1, 1.5, 0.)),
          "the saw-bay entry remains open");
    check(!world.visible_at(saw_point(.5, 1.5, 2.4), saw_point(-4., 1.5, 2.4)) &&
              !world.visible_at(saw_point(.5, 1.5, 0.), saw_point(.5, 4.5, 0.)),
          "the saw-bay wall and ceiling supply actual cover");
    const auto ramp_start = field.approach_point(1, Lane::Ramp, 1);
    const auto saw_body = world.spawn(roles[0], 1, ramp_start, bases[1].yaw);
    check(saw_body && world.possess(saw_body), "possess a soldier on the Ember approach");
    double saw_walk = 0.;
    for (const auto site : {std::array{5.8, 0.}, std::array{3.4, 0.}, std::array{1.1, 0.},
                            std::array{.5, -2.5}, std::array{.5, 2.35}, std::array{1.1, 0.},
                            std::array{3.4, 0.}, std::array{5.8, 0.}})
        saw_walk += walk(world, saw_body, saw_point(site[0], .17, site[1]));
    saw_walk += walk(world, saw_body, ramp_start);
    std::cout << "Ember saw recess approach and interior " << saw_walk << " m\n";
    world.end_player_session();
    check(world.withdraw_actor(saw_body), "clear the saw recess fixture");
    world.step();
    for (const auto &prop : field.props)
        if (prop.enabled && prop.visual == "gulch:hollow_trunk") {
            constexpr double floor=14.864214;
            const auto at=[&](double x,double z) { return space.offset(prop.position,x*prop.scale,floor*prop.scale,z*prop.scale,prop.yaw); };
            const auto centre=at(0.,0.);
            check(world.supported(centre,.58),"source-fitted shallow trunk cut has native support");
            check(!world.visible_at(space.offset(centre,0.,1.,0.),space.offset(centre,0.,-3.,0.)),
                  "solid cut surface blocks sight through the wood");
            const auto body=world.spawn(roles[0],0,centre,prop.yaw);
            check(body && world.possess(body),"possess a soldier on the shallow stump cut");
            double length=0.;
            for (const auto target : {at(2.,0.),at(2.,2.),at(-2.,2.),at(-2.,-2.),centre})
                length+=walk(world,body,target);
            std::cout << "Shallow hollow-trunk support route " << length << " m\n";
            world.end_player_session();world.withdraw_actor(body);world.step();
        }
    for (const auto &prop : field.props)
        if (prop.enabled && prop.name == "Surveyed camp tent") {
            const auto at=[&](double x,double z) {
                return field.terrain.surface(space.offset(prop.position,x*prop.scale,0.,z*prop.scale,prop.yaw));
            };
            const auto start=at(0.,1.8);
            const auto body=world.spawn(roles[0],0,start,prop.yaw);
            check(body && world.possess(body),"possess a soldier in a surveyed camp entrance");
            double length=0.;
            const double aisle = prop.visual == "gulch:moon_camp_tent" ? .15 : .6;
            for (const auto target : {at(0.,.3),at(aisle,.3),at(-aisle,.3),start})
                length+=walk(world,body,target);
            std::cout << "Dressed surveyed camp centre route " << length << " m\n";
            world.end_player_session();world.withdraw_actor(body);world.step();
        }
    for (const auto &prop : field.props)
        if (prop.enabled && prop.visual == "gulch:moon_gazebo") {
            const auto at = [&](double x, double z) { return space.offset(prop.position, x, .17, z, prop.yaw); };
            const auto body = world.spawn(roles[0], 0, at(0.,2.4), prop.yaw);
            check(body && world.possess(body), "possess a soldier on the surveyed gazebo floor");
            double length=0.;
            for (const auto target : {at(0.,0.),at(2.4,0.),at(-2.4,0.),at(0.,-2.4)})
                length+=walk(world,body,target);
            std::cout << "Surveyed gazebo open-floor route " << length << " m\n";
            world.end_player_session();
            check(world.withdraw_actor(body), "clear gazebo fixture");
            world.step();
        }
    for (std::size_t i = 2; i < supplies.size(); ++i) {
        const auto p = field.pickups[i];
        const auto yaw = bases[supplies[i].team].yaw;
        const auto at = [&](double x, double z) { return space.offset(p, x, 0., z, yaw); };
        const auto body = world.spawn(roles[0], supplies[i].team, p, yaw);
        check(body && world.possess(body), "possess a soldier inside a furnished pickup hut");
        double length = 0.;
        for (const auto target : {at(1.6, 2.2), at(1.6, -2.25), at(0., -2.25), at(-1.35, -1.35),
                                  at(-1.35, 1.6), at(0., 2.7), p})
            length += walk(world, body, target);
        std::cout << "Furnished hut " << i << " centre and side route " << length << " m\n";
        world.end_player_session();
        check(world.withdraw_actor(body), "clear the furnished hut fixture");
        world.step();
    }
    for (const auto &prop : field.props) {
        if (!prop.enabled || (prop.name != "Lumber shed" && prop.name != "Carved stone in the forest hollow" &&
                              prop.name != "Carved stone beside the woodland track"))
            continue;
        const bool mill = prop.name == "Lumber shed";
        const auto at = [&](double x, double z) {
            const auto point = space.offset(prop.position, x * prop.scale, mill ? .115 * prop.scale : 0.,
                                            z * prop.scale, prop.yaw);
            return mill ? point : field.terrain.surface(point);
        };
        const auto start = mill ? at(0., 3.5) : at(-2.8, 3.3);
        const auto body = world.spawn(roles[0], 0, start, prop.yaw);
        check(body && world.possess(body), "possess a soldier in a dressed side area");
        double length = 0.;
        if (mill)
            for (const auto target : {at(-3., 3.3), at(-3., .55), at(3., .55), at(3., 3.3), start})
                length += walk(world, body, target);
        else
            for (const auto target : {at(0., 3.3), at(2.8, 3.3), start})
                length += walk(world, body, target);
        std::cout << prop.name << " native side-area walk " << length << " m\n";
        world.end_player_session();
        check(world.withdraw_actor(body), "clear the side-area fixture");
        world.step();
    }
}

void test_upper_approach_details(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &space = field.terrain.space();
    for (int team = 0; team < team_count; ++team) {
        if (team == 0) {
            const auto planter = std::ranges::find(field.props, "gulch:moon_upper_court_planter_detail",
                                                   &PropPlacement::visual);
            check(planter != field.props.end() && planter->enabled,
                  "the supported Moonwood upper-court planter has its authored detail");
            const auto marker = std::ranges::find(field.props, "gulch:moon_roof_marker", &PropPlacement::visual);
            check(marker != field.props.end() && marker->enabled, "the Moonwood roof-path marker remains present");
            const auto up = space.frame(marker->position, marker->yaw).up;
            for (const double x : {-1.85, 0., 1.85})
                for (const double z : {-1.65, 0., 1.65}) {
                    const auto earth = field.terrain.surface(space.offset(marker->position, x, 0., z, marker->yaw));
                    const double rise = space.dot(space.log(marker->position, earth), up);
                    check(rise > -4.7 && rise < .15,
                          "the entire marker footing meets its shelf without burying the posts");
                }
            check(world.visible_at(space.offset(field.roof_point(0, 4), 0., 1.66, 0.),
                                   space.offset(marker->position, 0., 1.63, 0.)),
                  "the marker's centre remains visible from the roof path");
        }
        world.set_prop_enabled(world.objects()[field.barriers[team][2]].handle, false);
        check(world.visible_at(field.hall_point(team, -18.7, hall::connector_floor + 1.6, 17.8),
                               field.hall_point(team, -18.7, hall::connector_floor + 1.6, 21.0)),
              "the open upper connector keeps a clear central sightline");
        if (team == 1)
            check(!world.visible_at(field.hall_point(team, -18.58, 7.65, 23.0),
                                    field.hall_point(team, -18.58, 7.65, 20.0)),
                  "the visible Ember entrance canopy has physical collision");
        const std::string_view id = team == 0 ? "gulch:moon_upper_approach_gateway" : "gulch:ember_upper_gateway";
        const auto gate = std::ranges::find(field.props, id, &PropPlacement::visual);
        check(gate != field.props.end() && gate->enabled, "each upper approach has its faction gateway");
        const auto at = [&](double x, double z) {
            return field.terrain.surface(space.offset(gate->position, x, 0., z, gate->yaw));
        };
        const auto up = space.frame(gate->position, gate->yaw).up;
        const double jamb = team == 0 ? 5.8 : 5.3;
        for (double side : {-1., 1.}) {
            const double end = team == 0 ? 1.6 : .45;
            for (double along : {-end, 0., end}) {
                const auto foot = at(side * jamb, along);
                const auto ground_rise = space.dot(space.log(gate->position, foot), up);
                std::cout << "Team " << team << " gateway foot " << side << ", " << along
                          << " ground offset " << ground_rise << " m\n";
                check(ground_rise > -11.5 && ground_rise < 3.,
                      "gateway foundations meet the bank without burying the entrance");
            }
        }
        check(world.visible_at(space.offset(at(0., -3.), 0., 1.6, 0.),
                               space.offset(at(0., 3.), 0., 1.6, 0.)),
              "the gateway has an unobstructed central opening");
        const auto body = world.spawn(roles[0], team, at(0., -3.8), gate->yaw);
        check(body && world.possess(body), "possess a soldier at the upper gateway");
        double travelled = 0.;
        for (const auto site : {std::array{0., 3.8}, std::array{1.6, 3.8}, std::array{1.6, -3.8},
                                std::array{-1.6, -3.8}, std::array{-1.6, 3.8}, std::array{0., -3.8}})
            travelled += walk(world, body, at(site[0], site[1]));
        std::cout << "Team " << team << " upper gateway clear-lane walk " << travelled << " m\n";
        world.end_player_session();
        check(world.withdraw_actor(body), "clear the upper gateway fixture");
        world.step();

        unsigned pieces = 0;
        for (const auto &prop : field.props)
            if (prop.enabled && (team == 0 ? prop.name.starts_with("Moonwood roof approach ") ||
                                              prop.name.starts_with("Moonwood upper ramp ")
                                        : prop.name.starts_with("Ember roof approach ") ||
                                              prop.name.starts_with("Ember upper ramp ")))
                ++pieces;
        std::cout << "Team " << team << " grounded upper-route pieces " << pieces << '\n';
        check(pieces >= 3, "both upper approaches retain multiple grounded detail pieces");
    }
}
void test_survey_placement(const Battlefield &field) {
    const auto &space=field.terrain.space();
    unsigned hollows=0,cranes=0,tents=0,gazebos=0;
    for (const auto &prop:field.props) {
        if (!prop.enabled) continue;
        hollows+=prop.visual=="gulch:hollow_trunk";
        cranes+=prop.name=="Timber hoist";
        tents+=prop.name=="Surveyed camp tent";
        if (prop.name=="Surveyed woodland gazebo") {
            ++gazebos;const auto p=space.fermi(prop.position);
            check(std::hypot(p[0]+55.7813,p[1]-271.0176)<.01,"gazebo retains independent source horizontal origin");
        }
    }
    check(hollows==2 && cranes==4 && tents==5 && gazebos==1,"survey landmarks are present; one route-conflicting tent is explicitly omitted");
    unsigned wet=0;
    for (double n=-30.;n<=21.;n+=1.)
        for (double w=-144.;w<=110.;w+=1.) {
            const auto point=field.surface(w,n);const double height=space.height(point);
            if (!field.terrain.flooded(space.ground(point),height)) continue;
            const double depth=field.terrain.water_level_at(point)-height;
            check(depth>0. && depth<=.650001,"surveyed water intersections stay shallow");
            check(field.terrain.legal(point),"shallow liquid retains native ground support");
            ++wet;
        }
    std::cout << "Surveyed landmarks: " << hollows << " hollow trunks, " << cranes << " hoists, " << tents
              << " tents, " << gazebos << " gazebo; " << wet << " exposed shallow-water metre samples\n";
}
} // namespace

int main(int argc, char **argv) {
    try {
        std::cout << std::unitbuf;
        const std::string_view mode = argc >= 3 ? argv[2] : "";
        const std::string_view player = argc >= 6 ? argv[5] : "watch";
        if (argc < 2 || argc > 6 || (argc >= 3 && mode != "ai" && mode != "unlimited" && mode != "roof" && mode != "base" && mode != "wave-native" && mode != "wave" && mode != "recovery") ||
            (player != "watch" && player != "moonwood" && player != "ember"))
            throw std::runtime_error(
                "Usage: curved_gulch_tests ROOT [base|roof|wave|wave-native|recovery|ai|unlimited [SEED [SECONDS [watch|moonwood|ember]]]]");
        const auto assets = std::filesystem::path(argv[1]) / "assets";
        const auto catalog = load_catalog(assets, {}, assets / "gulch", "gulch:timberline");
        if (mode.empty()) height_source_test(catalog);
        const auto seed = argc >= 4 ? std::stoul(argv[3]) : 489057u;
        const auto duration = argc >= 5 ? std::stoul(argv[4]) : 1'200u;
        const Battlefield field(seed);
        const auto &space = field.terrain.space();
        check(catalog.factions.size() == 2 && catalog.factions[0].id == "gulch:moonwood" &&
                  catalog.factions[1].id == "gulch:ember" &&
                  space.fermi(field.flags[0])[1] > 0. && space.fermi(field.flags[1])[1] < 0.,
              "Moonwood occupies the surveyed northern end and Ember the southern end");
        const double span = space.dist(field.flags[0], field.flags[1]);
        std::cout << "Flag span " << span << " m, reference " << reference_flag_span << " m\n";
        check(std::abs(span - reference_flag_span) < 3., "reference flag span within three metres");
        if (mode.empty() || mode == "base")
            test_exit_bend(catalog,field);
        if (mode == "base") {
            test_buried_tunnels(catalog, field);
            test_routes(catalog, field);
            test_upper_perimeter(catalog, field);
            test_small_area_routes(catalog, field);
            test_upper_approach_details(catalog, field);
        } else if (mode == "roof") {
            test_roof_navigation(catalog, field);
        } else if (mode == "wave-native" || mode == "wave") {
            test_graveyard_wave_traffic(catalog, field, mode == "wave-native");
        } else if (mode == "recovery") {
            test_bot_flag_recovery(catalog, field);
        } else if (!mode.empty()) {
            const bool unlimited = mode == "unlimited";
            Match match(catalog, field);
            if (unlimited)
                check(match.set_captures_to_win(unlimited_captures), "set unlimited captures");
            if (player == "watch")
                match.watch();
            else
                check(match.join(player == "moonwood" ? 0 : 1, 0), "admit a possessed slot");
            const auto start = std::chrono::steady_clock::now();
            auto scores = match.scores();
            double slowest_tick_ms = 0.;
            Tick ticks_over_budget = 0;
            for (Tick tick = 0; tick < seconds(duration) && match.phase() != Phase::Complete; ++tick) {
                match.step();
                const auto tick_ms = match.world().stats().last_tick_ms;
                slowest_tick_ms = std::max(slowest_tick_ms, tick_ms);
                ticks_over_budget += tick_ms > limits::step * 1000;
                if (match.scores() != scores) {
                    scores = match.scores();
                    std::cout << "Capture at tick " << match.now() << ' ' << scores[0] << '-' << scores[1]
                              << '\n' << std::flush;
                }
            }
            const auto elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            const auto &stats = match.world().stats();
            const auto &mode = match.stats();
            std::cout << "AI " << match.scores()[0] << '-' << match.scores()[1] << " at " << match.now()
                      << " ticks, paths " << stats.paths << ", failures " << stats.path_failures
                      << ", flag takes " << mode.takes << ", drops " << mode.drops << ", returns "
                      << mode.returns << ", auto-returns " << mode.automatic_returns << ", respawns "
                      << mode.respawns << ", player respawns " << mode.possession_transfers << ", pickups "
                      << mode.pickups << ", seed " << seed << ", " << player
                      << ", " << elapsed << " wall seconds, slowest tick " << slowest_tick_ms << " ms, "
                      << ticks_over_budget << " ticks over the 30 Hz budget\n";
            for (int team = 0; team < team_count; ++team) {
                const auto &flag = match.flags()[team];
                const auto p = space.fermi(flag.point);
                std::cout << "Flag " << team << " state " << static_cast<int>(flag.state) << " carrier "
                          << flag.carrier.ref << " at " << p[0] << ',' << p[1] << ',' << p[2] << "\n";
            }
            for (const auto body : match.world().actors()) {
                const auto &actor = *match.world().inspect(body);
                const auto p = space.fermi(actor.position);
                std::cout << actor.faction << ' ' << actor.base << ' ' << body.ref << " at " << p[0] << ','
                          << p[1] << ',' << p[2] << " moving " << actor.moving << " route "
                          << actor.route.size();
                if (actor.tactical_order) {
                    const auto goal = space.fermi(actor.tactical_order->destination);
                    std::cout << " goal " << goal[0] << ',' << goal[1] << ',' << goal[2];
                }
                std::cout << '\n';
            }
            for (const auto &failure : match.world().path_failure_details()) {
                const auto a = space.fermi(failure.from), b = space.fermi(failure.requested);
                std::cout << failure.reason << " at " << a[0] << ',' << a[1] << ',' << a[2] << " toward "
                          << b[0] << ',' << b[1] << ',' << b[2] << "\n";
            }
            if (unlimited)
                check(match.phase() == Phase::Battle && match.winner() < 0 &&
                          std::max(scores[0], scores[1]) > default_captures_to_win,
                      "autonomous play continues past the normal victory target in unlimited mode");
            else
                check(match.phase() == Phase::Complete, "autonomous match reaches three captures");
        } else {
            test_scale(field);
            test_survey_placement(field);
            test_buried_tunnels(catalog, field);
            test_rules(catalog, field);
            std::cout << "flag learning and autonomous admission checks\n";
            test_flag_rewards(catalog, field, assets);
            test_autonomous_flag_orders(catalog, field, assets);
            test_autonomous_flag_scene(catalog, field);
            test_flag_observation_goal(catalog, field);
            test_score_settings(catalog, field);
            test_return_tick_and_respawn(catalog, field);
            test_routes(catalog, field);
            test_upper_perimeter(catalog, field);
            test_roof_navigation(catalog, field);
            test_tunnel_navigation(catalog, field);
            test_graveyard_wave_traffic(catalog, field);
            test_bot_flag_recovery(catalog, field);
            test_supplies(catalog, field);
            test_small_area_routes(catalog, field);
            test_upper_approach_details(catalog, field);
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
