#include "modes/cinderlock/match.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace curved;
using namespace curved::cinderlock;

namespace {

void require(bool condition, std::string_view explanation) {
    if (!condition)
        throw std::runtime_error(std::string(explanation));
}

void advance(Match &match, Tick ticks) {
    for (Tick i = 0; i < ticks; ++i)
        match.step();
}

Handle teammate(const World &world, int faction) {
    for (const auto handle : world.actors())
        if (world.inspect(handle)->faction == faction)
            return handle;
    throw std::runtime_error("Test faction has no live actor");
}

void park(World &world, Handle body, h3::Vec at) {
    const auto &space = world.terrain().space();
    const auto floor = world.walking_surface(at, at, .54);
    if (!world.teleport(body, floor.value_or(at)) || space.dist(world.inspect(body)->position, at) > .7) {
        const auto station = space.fermi(at);
        std::cerr << "Could not take footing at " << station[0] << ',' << station[1] << ',' << station[2]
                  << '\n';
        for (const auto &prop : world.objects())
            if (prop.enabled && !prop.colliders.empty() && object_body_overlap(prop, space, at, .55, 1.9))
                std::cerr << "  Position overlaps " << prop.base << '\n';
        throw std::runtime_error("Fixture teleported to the wrong storey or could not admit a capsule");
    }
}

void test_rules() {
    Control equal{{3, 3}, Rules::ownership + 200};
    equal.advance(0);
    require(equal.owner() == 1 && equal.pressure == Rules::ownership + 200, "equal occupancy retains owner");
    Control close{{1, 2}}, wider{{1, 7}}, one{{0, 1}};
    close.advance(0);
    wider.advance(0);
    one.advance(0);
    require(close.pressure == Rules::contested_step && close.pressure == wider.pressure &&
                one.pressure == Rules::clear_step && one.owner() < 0,
            "bounded and distinct contested/uncontested speeds");
    equal.advance(-1);
    require(equal.pressure == Rules::ownership + 200 - Rules::death_swing && equal.owner() == -1,
            "death shifts pressure into the neutral band immediately");
    Score score{{1498, 773}};
    score.add({Rules::delivery, 0});
    require(score.complete && score.winner == 0 && score.totals == std::array{1500, 773},
            "capped delivery pays +2");
    score.add({0, Rules::delivery});
    require(score.totals[1] == 773, "completed score is final");
    Score tie{{1498, 1488}};
    tie.add({Rules::delivery, Rules::delivery});
    require(tie.complete && tie.winner == -1 && tie.totals == std::array{1500, 1500},
            "same-tick cap is a draw");
}

void walk(World &world, Handle body, h3::Vec target, Match *match = nullptr) {
    const auto &space = world.terrain().space();
    const double initial = space.dist(world.inspect(body)->position, target);
    const auto budget = static_cast<unsigned>(90. + initial * 26.);
    for (unsigned i = 0; i < budget; ++i) {
        const auto *actor = world.inspect(body);
        require(actor != nullptr, "walker survived native contact");
        if (space.dist(actor->position, target) < .65) {
            world.player_intent({.target = {}, .cancelled = true});
            return;
        }
        const auto base = space.ground(actor->position);
        const auto dir = space.log(base, space.ground(target));
        const auto frame = space.frame(base);
        const auto length = std::max(.02, space.norm(dir));
        world.player_intent({.east = space.dot(dir, frame.east) / length,
                             .north = space.dot(dir, frame.north) / length,
                             .target = {}});
        if (match)
            match->step();
        else
            world.step();
    }
    const auto at = space.fermi(world.inspect(body)->position), want = space.fermi(target);
    std::cerr << "Walker at " << at[0] << ',' << at[1] << ',' << at[2] << " toward " << want[0] << ','
              << want[1] << ',' << want[2] << '\n';
    const auto feet = world.inspect(body)->position;
    const auto probe = space.interpolate(feet, target, std::min(1., .50 / space.dist(feet, target)));
    for (const auto &prop : world.objects())
        if (prop.enabled && !prop.colliders.empty() && object_body_overlap(prop, space, probe, .55, 1.9))
            std::cerr << "Body probe overlaps " << prop.base << '\n';
    throw std::runtime_error("Possessed actor could not walk to the requested footing");
}

std::size_t excavation_occlusions(const Terrain &terrain, h3::Vec from, h3::Vec to) {
    // The terrain lining is rendered independently of terrain admission.
    // Intersect its actual triangles with an eye-height segment in one local
    // tangent frame, over the short length of a single covered approach.
    const auto &space = terrain.space();
    const auto frame = space.frame(from);
    const auto local = [&](h3::Vec point) {
        const auto d = space.log(from, point);
        return std::array{space.dot(d, frame.east), space.dot(d, frame.up), space.dot(d, frame.north)};
    };
    const auto sub = [](auto a, auto b) { return std::array{a[0]-b[0], a[1]-b[1], a[2]-b[2]}; };
    const auto cross = [](auto a, auto b) {
        return std::array{a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
    };
    const auto dot = [](auto a, auto b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; };
    const auto direction = local(to);
    std::size_t hits = 0;
    for (const auto &face : terrain.excavation_faces()) {
        const auto a = local(face[0]), b = local(face[1]), c = local(face[2]);
        const auto e1 = sub(b, a), e2 = sub(c, a), p = cross(direction, e2);
        const double determinant = dot(e1, p);
        if (std::abs(determinant) < 1e-9)
            continue;
        const auto offset = sub(std::array{0., 0., 0.}, a);
        const double u = dot(offset, p) / determinant;
        const auto q = cross(offset, e1);
        const double v = dot(direction, q) / determinant, t = dot(e2, q) / determinant;
        if (u >= 0. && v >= 0. && u + v <= 1. && t > .001 && t < .999)
            ++hits;
    }
    return hits;
}

double jump_to_lower_passage(World &world, Handle body, h3::Vec target, bool use_jump = true,
                             Match *match = nullptr) {
    const auto &space = world.terrain().space();
    const double upper = space.height(world.inspect(body)->position);
    double lowest = upper;
    bool jumped = false, airborne = false;
    for (unsigned i = 0; i < seconds(8); ++i) {
        const auto *actor = world.inspect(body);
        require(actor != nullptr, "the dropping actor remains alive");
        for (const auto &object : world.objects()) {
            if (!object.enabled || object.base != "cinderlock:gallery_roof") continue;
            const double vertical = space.height(actor->position) - space.height(object.position);
            if (vertical > 6.72 || vertical + 1.9 < 6.32) continue;
            const auto axes = space.frame(object.position, object.yaw);
            const auto delta = space.log(object.position, actor->position);
            const double radius = world.catalog().units.at(actor->base).radius;
            require(std::abs(space.dot(delta, axes.east)) > 4.6 + radius ||
                        std::abs(space.dot(delta, axes.north)) > 2.05 + radius,
                    "the visible far-end roof does not cover the jump or fall lane");
        }
        const double height = space.height(actor->position);
        lowest = std::min(lowest, height);
        airborne |= actor->airborne;
        if (airborne && !actor->airborne && upper - lowest > 5.) {
            world.player_intent({.target = {}, .cancelled = true});
            return upper - lowest;
        }
        const auto base = space.ground(actor->position);
        const auto direction = space.log(base, space.ground(target));
        const auto frame = space.frame(base);
        const double length = std::max(.02, space.norm(direction));
        world.player_intent({.east = space.dot(direction, frame.east) / length,
                             .north = space.dot(direction, frame.north) / length, .target = {}});
        if (use_jump && !jumped && i >= 4)
            jumped = world.jump(body);
        if (match)
            match->step();
        else
            world.step();
    }
    const auto at = space.fermi(world.inspect(body)->position), want = space.fermi(target);
    std::cerr << "Drop stalled at " << at[0] << ',' << at[1] << ',' << at[2] << " toward "
              << want[0] << ',' << want[1] << ',' << want[2] << ", jumped " << jumped
              << ", airborne " << airborne << ", height change " << upper - lowest << '\n';
    throw std::runtime_error("a normal jump or walk-off did not land in the lower passage");
}

void test_start_approaches(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0.;
    world.set_fast_forward(true);
    const auto &space = field.terrain.space();
    const auto walker = world.spawn(roles[0], 0, field.start_slot(0, 2));
    require(walker && world.possess(walker), "spawned walker for the four start approaches");
    for (const auto &room : field.rooms) {
        world.set_prop_enabled(world.objects()[room.barrier].handle, false);
        world.set_prop_enabled(world.objects()[room.second_barrier].handle, false);
    }
    unsigned failures = 0;
    for (std::size_t index = 0; index < covered_routes.size(); ++index) {
        try {
            const auto team = index / 2;
            const auto &room = field.rooms[team];
            const auto &route = covered_routes[index];
            const auto point = [&](const auto &xyz) {
                const auto q = source_station(xyz[0], xyz[1]);
                return space.from_fermi(q[0], q[1], source_height(xyz[2]));
            };
            const auto entrance = point(route.entrance), exit = point(route.exit);
            const auto gate = world.objects()[index % 2 ? room.second_barrier : room.barrier].position;
            std::array<h3::Vec, 3> floor{};
            for (std::size_t i = 0; i < floor.size(); ++i) {
                const auto requested = space.interpolate(entrance, exit, i * .5);
                const auto supported = world.walking_surface(requested, requested, .53);
                require(supported && space.dist(*supported, requested) < .7,
                        "covered approach has a supported floor at the intended level");
                floor[i] = *supported;
            }
            const auto eye_a = space.offset(floor[0], 0., 1.7, 0.);
            const auto eye_b = space.offset(floor[2], 0., 1.7, 0.);
            const auto lining_hits = excavation_occlusions(field.terrain, eye_a, eye_b);
            std::cout << "Start approach " << index << " eye-height lining intersections " << lining_hits
                      << ", terrain sight " << field.terrain.line_of_sight(eye_a, eye_b) << '\n';
            require(space.height(gate) - space.height(floor[0]) > 6.,
                    "the gate shelf is above the source-surveyed lower passage");
            for (const bool use_jump : {false, true}) {
                park(world, walker, field.start_slot(team, 2));
                walk(world, walker, gate);
                const double drop = jump_to_lower_passage(world, walker, floor[1], use_jump);
                walk(world, walker, floor[2]);
                std::cout << "Start approach " << index << (use_jump ? " jump " : " walk-off ") << drop
                          << " m passed\n";
            }
            require(!lining_hits, "rendered terrain lining must not seal the covered approach");
        } catch (const std::exception &error) {
            ++failures;
            std::cerr << "Start approach " << index << " - " << error.what() << '\n';
        }
    }
    require(!failures, "both exits from each starting room support a possessed drop to the lower passage");
}

void probe_rail_profile(const Battlefield &field) {
    const auto &space = field.terrain.space();
    const auto inspect = [&](const char *name, const RailCurve &curve) {
        std::cout << name << " length " << curve.length() << '\n';
        const auto points = curve.points();
        for (std::size_t i = 1; i < points.size(); ++i) {
            const double step = space.dist(points[i - 1], points[i]);
            if (step < 1.) continue;
            const auto a = space.fermi(points[i - 1]), b = space.fermi(points[i]);
            std::cout << "  step " << step << " source " << source_origin[0] - a[1] / source_scale << ','
                      << source_origin[1] - a[0] / source_scale << ',' << a[2] << " -> "
                      << source_origin[0] - b[1] / source_scale << ','
                      << source_origin[1] - b[0] / source_scale << ',' << b[2] << '\n';
        }
    };
    inspect("north stem", field.tracks.stem[0]);
    inspect("north west", field.tracks.branches[0][0]);
    inspect("north east", field.tracks.branches[0][1]);
    inspect("east stem", field.tracks.stem[1]);
    inspect("east south", field.tracks.branches[1][0]);
    inspect("east north", field.tracks.branches[1][1]);
    inspect("south", field.tracks.stem[2]);
}

void test_rail_walk(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0.;
    world.set_fast_forward(true);
    const auto &space = field.terrain.space();
    const auto walker = world.spawn(roles[0], 0, field.start_slot(0, 2));
    require(walker && world.possess(walker), "spawned walker for the cart tracks");
    unsigned failures = 0;
    for (std::size_t line = 0; line < cart_count; ++line) {
        const auto branches = line < switch_count ? 2u : 1u;
        for (unsigned branch = 0; branch < branches; ++branch) {
            try {
                park(world, walker, field.tracks.stem[line].sample(space, 0.).point);
                const auto follow = [&](const RailCurve &curve, bool terminal) {
                    const double end = std::max(0., curve.length() - (terminal ? 6. : 0.));
                    for (double distance = 3.; distance < end; distance += 3.)
                        walk(world, walker, curve.sample(space, distance).point);
                    walk(world, walker, curve.sample(space, end).point);
                };
                follow(field.tracks.stem[line], line == 2);
                if (line < switch_count)
                    follow(field.tracks.branches[line][branch], true);
                std::cout << "Possessed rail traversal " << line << ':' << branch << " passed\n";
            } catch (const std::exception &error) {
                ++failures;
                std::cerr << "Possessed rail traversal " << line << ':' << branch << " - " << error.what() << '\n';
            }
        }
    }
    require(!failures, "all five cart approaches are traversable by a possessed actor");
}

void test_respawn_drops(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    for (int team = 0; team < 2; ++team) {
        Match match(catalog, field);
        auto &world = match.world();
        world.ai = false;
        world.set_fast_forward(true);
        require(match.join(team, 0), "join the faction before its respawn test");
        const auto player = world.possessed();
        const auto observes_own_drop = [&](Handle body) {
            const auto seen = world.controller_objects(body);
            return std::ranges::any_of(seen, [&](const auto &sighting) {
                const auto &object = sighting.object;
                return object.kind == AutonomousKind::Exit && object.team == team && sighting.state_known &&
                       object.available && !object.interactable && object.variant == 3 && object.approach.has_value();
            });
        };
        require(!observes_own_drop(player), "the starting ledge is not offered before gates open");
        // Keep unrelated test bodies away from the doorway without moving the
        // player. Their normal match identities and wave state remain intact.
        unsigned index = 0;
        for (const auto actor : world.actors()) {
            if (actor == player)
                continue;
            const auto destination = field.surface({-35. + (index % 7) * 3., -30. + (index / 7) * 3.});
            require(world.relocate_actor(actor, destination), "position unrelated respawn-fixture bodies");
            ++index;
        }
        advance(match, Rules::prepare);
        require(observes_own_drop(player), "the opened starting ledge is visible to the controller");
        world.combat = false;
        require(world.kill(player), "kill the possessed actor for a real resurrection wave");
        advance(match, 1);
        require(match.fallen() && match.release_to_hall(), "release the fallen player");
        advance(match, Rules::wave + 1);
        const auto respawned = world.possessed();
        require(respawned && respawned != player && match.stats().player_respawns == 1,
                "the wave restores possession to a new body");
        require(observes_own_drop(respawned), "the starting ledge is visible again after resurrection");
        require(space.dist(space.ground(world.inspect(respawned)->position),
                           space.ground(field.rooms[team].floor)) < 10.,
                "the resurrected body starts in its own raised room");
        const auto *actor = world.inspect(respawned);
        const auto at = space.fermi(actor->position),
                   forward = space.fermi(space.offset(actor->position, 0., 0., .01, actor->yaw));
        const double source_angle = std::atan2(-(forward[0] - at[0]), -(forward[1] - at[1]));
        const double qualified = (team ? 310.3292847 : 125.7676697) * std::numbers::pi / 180.;
        require(std::abs(std::remainder(source_angle - qualified, 2. * std::numbers::pi)) < .002,
                "resurrection retains the separately qualified historical faction facing");
        walk(world, respawned, field.rooms[team].gate, &match);
        const double drop = jump_to_lower_passage(world, respawned, field.rooms[team].muster, true, &match);
        walk(world, respawned, field.rooms[team].muster, &match);
        require(!observes_own_drop(respawned), "the starting ledge is no longer offered after the drop");
        std::cout << "Faction " << team << " post-resurrection native drop " << drop << " m passed\n";
    }
}

void test_liquid_depths(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0.;
    world.set_fast_forward(true);
    const auto &space = field.terrain.space();
    const auto at = [&](double x, double y, double z = 319.54398) {
        const auto q = source_station(x, y);
        return space.from_fermi(q[0], q[1], source_height(z));
    };
    struct Sample { double x, y, surface, bed, tolerance; unsigned region; };
    // Source liquid-cell centres and independent upward-face intersections.
    // A sampled bed does not establish an exact live-server collision mesh.
    constexpr std::array samples{
        Sample{871.731,389.972,335.060,313.849,1.0,1},
        Sample{821.731,385.805,335.060,314.339,1.0,1},
        Sample{823.385,386.444,335.060,314.237,1.0,1},
        Sample{538.398,389.972,346.242,345.562,1.0,2}};
    for (const auto &sample : samples) {
        const auto point = at(sample.x, sample.y);
        const auto column = world.water_column(point);
        std::cout << "Water " << sample.x << ',' << sample.y << " present " << column.present
                  << " region " << column.region << " surface " << column.surface << " bed " << column.bed
                  << " depth " << column.surface - column.bed << '\n';
        require(column.present && column.region == sample.region, "surveyed water belongs to the correct basin");
        require(std::abs(column.surface - source_height(sample.surface)) < .12,
                "water surface follows its source liquid elevation");
        require(std::abs(column.bed - source_height(sample.bed)) < sample.tolerance,
                "water depth retains the sampled submerged source floor");
    }
    const auto lava = at(563.398, 89.972);
    const auto lava_xy = space.fermi(lava);
    require(in_slag({lava_xy[0], lava_xy[1]}) &&
                std::abs(liquid_surface(lava_xy[0], lava_xy[1]) - source_height(290.112)) < .12 &&
                std::abs(field.terrain.height(lava) - source_height(281.886)) < 1.,
            "magma surface and a sampled floor retain their source elevations");
    const auto walker = world.spawn(roles[0], 0, field.start_slot(0, 2));
    require(walker && world.possess(walker), "spawned a swimmer for the northern basin");
    const auto start = at(871.731, 389.972, 335.50);
    require(world.relocate_actor(walker, start), "place the swimmer above the surveyed water");
    for (unsigned i = 0; i < 160 && !world.inspect(walker)->water.swimming(); ++i)
        world.step();
    require(world.inspect(walker)->water.swimming(), "the northern pool admits native surface swimming");
    const double surface_height = space.height(world.inspect(walker)->position);
    PlayerIntent dive; dive.swim_vertical = -1.;
    world.player_intent(dive);
    for (unsigned i = 0; i < 45; ++i)
        world.step();
    require(world.inspect(walker)->water.mouth_wet &&
                space.height(world.inspect(walker)->position) < surface_height - 2.,
            "a possessed actor can dive beneath the northern pool's actual surface");
    PlayerIntent ascend; ascend.swim_vertical = 1.;
    world.player_intent(ascend);
    for (unsigned i = 0; i < 150; ++i)
        world.step();
    require(world.inspect(walker)->water.swimming() && !world.inspect(walker)->water.mouth_wet,
            "the swimmer can return to breathable surface water");
    const auto bridge_water = at(821.731, 385.805, 335.50);
    require(world.relocate_actor(walker, bridge_water), "place the swimmer beside the measured bridge");
    world.player_intent({.target = {}, .cancelled = true});
    for (unsigned i = 0; i < 160 && !world.inspect(walker)->water.swimming(); ++i)
        world.step();
    require(world.inspect(walker)->water.swimming(), "the measured bridge shoulder admits native swimming");
    const double bridge_surface = space.height(world.inspect(walker)->position);
    world.player_intent(dive);
    for (unsigned i = 0; i < 45; ++i)
        world.step();
    require(world.inspect(walker)->water.mouth_wet &&
                space.height(world.inspect(walker)->position) < bridge_surface - 2.,
            "the measured submerged bridge shoulder admits a real dive");
    const auto bridge_target = at(830., 389., 330.);
    const auto target_column = world.water_column(bridge_target);
    require(target_column.present && std::abs(target_column.bed - source_height(314.404)) < 1.,
            "the bridge crossing retains the source-sampled bed beyond the first water cell");
    bool crossed = false;
    for (unsigned i = 0; i < seconds(12); ++i) {
        const auto *actor = world.inspect(walker);
        require(actor && actor->water.swimming(), "the bridge swimmer remains alive and in water");
        const auto base = space.ground(actor->position), target = space.ground(bridge_target);
        if (space.dist(base, target) < .8) { crossed = true; break; }
        const auto direction = space.log(base, target);
        const auto frame = space.frame(base);
        const double length = std::max(.02, space.norm(direction));
        world.player_intent({.east = space.dot(direction, frame.east) / length,
                             .north = space.dot(direction, frame.north) / length});
        world.step();
    }
    require(crossed, "a possessed swimmer can cross the sampled deep water beside the bridge");
    world.player_intent(ascend);
    for (unsigned i = 0; i < 150; ++i)
        world.step();
    require(world.inspect(walker)->water.swimming() && !world.inspect(walker)->water.mouth_wet,
            "the bridge-side swimmer can return to breathable surface water");
    const auto shallow_site = at(538.398, 389.972);
    const auto shallow = world.water_column(shallow_site);
    const auto shallow_q = space.fermi(shallow_site);
    require(world.relocate_actor(walker, space.from_fermi(shallow_q[0], shallow_q[1], shallow.bed + .03)),
            "place the actor in the shallow waterfall recess");
    world.player_intent({.target = {}, .cancelled = true});
    for (unsigned i = 0; i < 8; ++i)
        world.step();
    require(world.inspect(walker) && world.inspect(walker)->water.mode == water::Mode::Wade,
            "the shallow source recess is waded rather than treated as a deep pool");
    std::cout << "Northern basin dive and bridge-side dive, crossing and return passed\n";
}

void test_geometry(const Catalog &catalog, const Battlefield &field) {
    constexpr std::array expected_start_uv{Station{.6336521747546783, .3020387524694522},
                                           Station{.5298483872192482, .6647963227665104}};
    for (std::size_t i = 0; i < starts.size(); ++i) {
        const auto uv = source_ui_uv(starts[i]);
        require(std::hypot(uv[0] - expected_start_uv[i][0], uv[1] - expected_start_uv[i][1]) < 1e-8,
                "faction map icons use the pinned current UiMapAssignment projection");
    }
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0.;
    world.set_fast_forward(true);
    const auto &space = field.terrain.space();
    const auto origin = h3::origin();
    const auto north_site = source_station(source_origin[0] + 1., source_origin[1]),
               west_site = source_station(source_origin[0], source_origin[1] + 1.);
    const auto x = space.log(origin, space.from_fermi(north_site[0], north_site[1])),
               y = space.log(origin, space.from_fermi(west_site[0], west_site[1])),
               z = space.log(origin, space.from_fermi(0., 0., source_scale));
    const double determinant =
        x.x * (y.y * z.z - y.z * z.y) - x.y * (y.x * z.z - y.z * z.x) + x.z * (y.x * z.y - y.y * z.x);
    require(std::abs(determinant - source_scale * source_scale * source_scale) < 1e-8,
            "full source XYZ registration preserves 3D chirality under the ordinary native camera");
    std::cout << "Source XYZ native tangent determinant " << determinant << " (positive)\n";
    const auto walker = world.spawn(roles[0], 0, field.start_slot(0, 2));
    require(walker && world.possess(walker), "spawned native walker in raised source room");
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &room = field.rooms[team];
        world.set_prop_enabled(world.objects()[room.barrier].handle, false);
        world.set_prop_enabled(world.objects()[room.second_barrier].handle, false);
        park(world, walker, field.start_slot(team, 2));
        require(world.indoors(world.inspect(walker)->position), "source start room publishes enclosure");
        walk(world, walker, room.gate);
        jump_to_lower_passage(world, walker, room.muster);
        walk(world, walker, room.muster);
    }
    constexpr std::array source_depot_height{359.284607, 363.920532, 298.092102, 346.971161};
    for (std::size_t i = 0; i < depots.size(); ++i) {
        const auto p = field.surface(depots[i]);
        std::cout << "Depot " << i << " native elevation " << space.height(p) << " reference "
                  << source_height(source_depot_height[i]) << "\n";
        require(std::abs(space.height(p) - source_height(source_depot_height[i])) < 1.5,
                "depot elevations follow the source datum");
    }
    // These are the archive's public-recreation control-polyline lengths in
    // source units. Native spline and curved-surface lengths are expected to
    // differ slightly, so this is a spacing/order check, not spline identity.
    constexpr std::array source_lengths{358.906, 464.317, 191.673, 303.313, 255.522};
    std::array<double, 5> actual_lengths{};
    for (std::size_t line = 0; line < switch_count; ++line)
        for (std::size_t branch = 0; branch < 2; ++branch)
            actual_lengths[line * 2 + branch] = field.tracks.stem[line].length() +
                                                 field.tracks.branches[line][branch].length();
    actual_lengths[4] = field.tracks.stem[2].length();
    for (std::size_t i = 0; i < actual_lengths.size(); ++i) {
        const double nominal = source_lengths[i] * source_scale;
        std::cout << "Cart path " << i << " native " << actual_lengths[i]
                  << " m, source-polyline nominal " << nominal << " m\n";
        require(std::abs(actual_lengths[i] - nominal) < nominal * .035,
                "cart route spacing follows the qualified reference polyline");
    }
    for (const auto p : field.pickups)
        park(world, walker, p);
    for (const auto &c : covered_routes) {
        const auto a = source_station(c.entrance[0], c.entrance[1]), b = source_station(c.exit[0], c.exit[1]);
        const auto from = space.from_fermi(a[0], a[1], source_height(c.entrance[2])),
                   to = space.from_fermi(b[0], b[1], source_height(c.exit[2]));
        const auto center = space.interpolate(from, to, .5), upper = field.terrain.surface(center);
        require(space.height(upper) - space.height(center) > 9.,
                "covered source approach retains real terrain above its lower floor");
        require(field.terrain.terrain_overhead(space.offset(center, 0., 1.7, 0.)) &&
                    field.terrain.solid_at(space.offset(center, 0., 12., 0.)),
                "the upper rock remains solid above each excavated start approach");
        const auto floor = world.walking_surface(center, center, .54);
        require(floor && space.dist(*floor, center) < .25, "lower passage has an independent native support");
    }
    unsigned failures = 0, checked = 0;
    const auto trace = [&](const RailCurve &curve) {
        for (double m = 0.; m < curve.length() - 5.; m += 1.5) {
            ++checked;
            const auto pose = curve.sample(space, m);
            const auto p = pose.point;
            const auto floor = world.walking_surface(p, p, .53);
            if (!floor || space.dist(*floor, p) > .20 ||
                !world.position_clear(floor.value_or(p), .53, walker)) {
                if (failures++ < 20) {
                    const auto q = space.fermi(p);
                    std::cerr << "Rail obstruction at " << q[0] << ',' << q[1] << ',' << q[2] << " floor "
                              << (floor ? space.height(*floor) : -999.) << " distance "
                              << (floor ? space.dist(*floor, p) : -999.) << "\n";
                    for (const auto &o : world.objects())
                        if (o.enabled && !o.colliders.empty() && object_body_overlap(o, space, p, .53, 1.9))
                            std::cerr << "  " << o.base << " " << o.name << "\n";
                }
            }
        }
    };
    for (const auto &curve : field.tracks.stem)
        trace(curve);
    for (const auto &fork : field.tracks.branches)
        for (const auto &curve : fork)
            trace(curve);
    std::cout << "Rail support probes " << checked << ", failures " << failures << "\n";
    require(!failures, "all five rail choices have clear native support");
    for (const auto &curve : field.tracks.branches[0]) {
        bool begun = false;
        for (double m = 0.; m < curve.length(); m += 3.) {
            const auto p = curve.sample(space, m).point;
            const auto q = space.fermi(p);
            if (!bridge_height(q[0], q[1], 10.5))
                continue;
            if (!begun) {
                park(world, walker, p);
                begun = true;
            } else
                walk(world, walker, p);
        }
    }
    constexpr std::array pickup_approaches{source_station(815., 283.), source_station(832., 49.),
                                           source_station(615.29, 79.45), source_station(564.71, 337.22)};
    for (std::size_t i = 0; i < field.pickups.size(); ++i) {
        park(world, walker, field.surface(pickup_approaches[i]));
        world.player_intent({});
        require(world.move_to(walker, field.pickups[i]), "pickup approach admits a native supported route");
        bool reached = false;
        for (unsigned step = 0; step < seconds(50); ++step) {
            const auto *actor = world.inspect(walker);
            require(actor != nullptr, "pickup walker survives the approach");
            if (space.dist(actor->position, field.pickups[i]) < .65) {
                reached = true;
                break;
            }
            world.step();
        }
        if (!reached)
            std::cerr << "Pickup approach failed for " << i << '\n';
        require(reached, "all four pickup recesses can be reached through native movement");
    }
    for (const auto &deck : surveyed_bridges) {
        const auto &a = deck.ends[0], &b = deck.ends[1];
        const auto from = space.from_fermi(a.east, a.north, a.height),
                   to = space.from_fermi(b.east, b.north, b.height);
        const int steps = std::max(2, int(std::ceil(space.dist(from, to) / 3.)));
        for (int step = 0; step <= steps; ++step) {
            const auto p = space.interpolate(from, to, .02 + .96 * step / steps);
            const auto floor = world.walking_surface(p, p, .53);
            require(floor && space.dist(*floor, p) < .25,
                    "measured deck axis retains continuous independent native support");
            if (!step)
                park(world, walker, *floor);
            else
                walk(world, walker, *floor);
        }
        std::cout << "Measured bridge: " << space.dist(from, to) << " native ambient metres, " << deck.width
                  << " m deck width; possessed traversal passed\n";
    }
    const auto stair_start = source_station(738.964934, 527.835585),
               stair_end = source_station(729.783989, 547.329306);
    const auto low = space.from_fermi(stair_start[0], stair_start[1], source_height(360.)),
               high = space.from_fermi(stair_end[0], stair_end[1], source_height(371.97));
    const auto low_floor = world.walking_surface(low, low, .53),
               high_floor = world.walking_surface(high, high, .53);
    require(low_floor && high_floor, "broad Troll stair has native supports at both landings");
    park(world, walker, *low_floor);
    walk(world, walker, *high_floor);
    // Follow the supported inside turn from the broad stair. A diagonal from
    // its outer edge to the far tile cuts across the open side of the landing.
    for (const auto xyz : {std::array{726., 546., 371.65317}, std::array{726., 552., 371.80954},
                           std::array{732., 552., 371.9675}, std::array{738., 552., 371.9675},
                           std::array{732., 552., 371.9675}, std::array{726., 552., 371.80954},
                           std::array{726., 546., 371.65317}}) {
        const auto q = source_station(xyz[0], xyz[1]);
        const auto target = space.from_fermi(q[0], q[1], source_height(xyz[2]));
        const auto floor = world.walking_surface(target, target, .53);
        require(floor && space.dist(*floor, target) < .3,
                "surveyed upper ruin tiles retain their measured elevation and native support");
        walk(world, walker, *floor);
    }
    walk(world, walker, *high_floor);
    walk(world, walker, *low_floor);
    std::cout << "Broad Troll stair possessed ascent, raised landing circulation and descent passed\n";
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t j = 0; j < 2; ++j)
            std::cout << "Route " << i << ':' << j << " native surface metres "
                      << field.tracks.stem[i].length() + field.tracks.branches[i][j].length() << "\n";
    std::cout << "Southern route native surface metres " << field.tracks.stem[2].length() << "\n";
    const auto wet = space.from_fermi(pool_center[0], pool_center[1], water_plane + .4);
    const auto column = world.water_column(wet);
    require(column.present && column.surface - column.bed > 2.,
            "reference basin has a genuine native water column");
    require(world.relocate_actor(walker, wet), "water entry admits a falling native body");
    for (unsigned i = 0; i < 160 && !world.inspect(walker)->water.swimming(); ++i)
        world.step();
    require(world.inspect(walker)->water.swimming(), "falling body enters the measured water region");
    require(!field.terrain.within_boundary(space.from_fermi(208., -450.)),
            "outer rock extent has bounded admission");
}

void test_match(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    world.ai = false;
    world.set_fast_forward(true);
    require(world.population() == 20 && match.phase() == Phase::Deployment,
            "ten living roster slots per side");
    for (const auto body : world.actors()) {
        const auto *actor = world.inspect(body);
        const auto q = space.fermi(actor->position),
                   next = space.fermi(space.offset(actor->position, 0., 0., .01, actor->yaw));
        const double source_angle = std::atan2(-(next[0] - q[0]), -(next[1] - q[1])),
                     expected = (actor->faction ? 310.3292847 : 125.7676697) * std::numbers::pi / 180.;
        require(std::abs(std::remainder(source_angle - expected, 2. * std::numbers::pi)) < .002,
                "actual deployed forward direction matches the qualified source bearing");
    }
    for (int team = 0; team < 2; ++team)
        for (std::size_t role = 0; role < roles.size(); ++role) {
            require(match.join(team, role), "all six shared classes are available on both teams");
            require(world.inspect(world.possessed())->base == roles[role] &&
                        world.inspect(world.possessed())->faction == team,
                    "deployment keeps the requested native class and team");
        }
    require(match.join(0, 0), "join a native class in Verdigris");
    const auto player = world.possessed();
    const auto opponent = teammate(world, 1);
    require(!match.interact(player), "preparation forbids switching");
    for (const auto &room : field.rooms)
        require(world.objects()[room.barrier].enabled && world.objects()[room.second_barrier].enabled,
                "both starting gates remain enabled during preparation");
    advance(match, Rules::prepare - 1);
    require(match.phase() == Phase::Preparation && match.gate_countdown() > 0. && !world.combat,
            "combat and gates remain locked during preparation");
    advance(match, 1);
    require(match.phase() == Phase::Battle && world.combat, "gates open on the fixed simulation clock");
    for (const auto &room : field.rooms)
        require(!world.objects()[room.barrier].enabled && !world.objects()[room.second_barrier].enabled,
                "the match opens both gates for each faction");
    world.combat = false; // Keep the exact scoring fixture independent of the AI exercise.
    require(!match.interact(player), "a distant body cannot start a throw");
    park(world, player, field.points[0]);
    require(match.interact(player), "Verdigris can channel condenser points");
    park(world, player, field.terrain.surface(space.offset(field.points[0], 4., 0., 0.)));
    advance(match, 1);
    require(!match.points()[0].operator_body && match.points()[0].branch == 0, "moving cancels the throw");
    advance(match, Rules::points_stagger);
    park(world, player, field.points[0]);
    park(world, opponent, field.points[1]);
    require(match.interact(player) && match.interact(opponent),
            "either faction can cast without owning a cart");
    advance(match, Rules::points_cast);
    require(match.points()[0].branch == 1 && match.points()[1].branch == 1, "both long paths selected");
    require(!match.interact(player), "finished throw respects cooldown");
    require(match.carts()[0].pose.point.t != 0 && match.carts()[0].distance > 0 &&
                match.carts()[0].control.owner() == -1 && match.score().totals == std::array{0, 0},
            "neutral cart departs and travels without scoring");

    park(world, player, field.pickups[0]);
    advance(match, 1);
    require(!match.pickup_ready(0) && match.stats().pickups[0] == 1 &&
                world.inspect(player)->values.effective(Value::DamageMultiplier) > 1.25,
            "first Berserking works");
    park(world, player, field.pickups[1]);
    advance(match, 1);
    require(!match.pickup_ready(1) && match.stats().pickups[1] == 1, "second Berserking works");
    world.damage_actor(player, 33.);
    const double damaged = world.inspect(player)->values.effective(Value::HealthCurrent);
    park(world, player, field.pickups[2]);
    advance(match, seconds(1) + 1);
    require(!match.pickup_ready(2) && world.inspect(player)->values.effective(Value::HealthCurrent) > damaged,
            "Kiln Restoration heals");
    park(world, player, field.pickups[3]);
    advance(match, 1);
    require(!match.pickup_ready(3) && match.stats().pickups[3] == 1, "cascade recess Restoration works");

    const auto kiln = match.carts()[2].pose.point;
    park(world, player, kiln);
    advance(match, seconds(3));
    require(match.carts()[2].control.owner() == 0, "uncontested majority claims the moving cart");
    park(world, player, match.carts()[2].pose.point);
    const auto approach = space.offset(match.carts()[2].pose.point, 0., 0., -3.1);
    park(world, opponent, field.terrain.surface(approach));
    const int pressure = match.carts()[2].control.pressure;
    const auto score = match.score().totals[0];
    advance(match, Rules::residual);
    require(match.carts()[2].control.occupants == std::array{1u, 1u} &&
                match.carts()[2].control.pressure == pressure && match.score().totals[0] == score + 1,
            "contested equal cart holds owner and yields one point in two seconds");
    require(world.kill(opponent), "test can inflict a native death");
    advance(match, 1);
    require(match.stats().death_swings > 0 && match.carts()[2].control.pressure < pressure,
            "a death in the control ring immediately shifts the meter");
    park(world, player, field.rooms[0].muster);
    advance(match, seconds(100));
    require(match.carts()[0].branch == 1 && match.carts()[1].branch == 1, "both routes latch at their fork");
    park(world, player, field.points[0]);
    require(match.interact(player), "the same switch can set a later cart");
    advance(match, Rules::points_cast);
    park(world, player, field.points[1]);
    require(match.interact(player), "the other switch can set a later cart");
    advance(match, Rules::points_cast);
    require(match.points()[0].branch == 0 && match.points()[1].branch == 0 && match.carts()[0].branch == 1 &&
                match.carts()[1].branch == 1,
            "latched cart ignores later throws");
    park(world, player, field.rooms[0].muster);
    require(world.kill(player), "kill the possessed actor");
    advance(match, 1);
    require(match.fallen() && match.release_to_hall(), "death exposes a player release request");
    advance(match, Rules::wave + 1);
    require(world.possessed() && world.possessed() != player && match.stats().player_respawns == 1,
            "resurrection wave transfers possession to a new native body");
    park(world, world.possessed(), field.rooms[0].muster);
    advance(match, seconds(350));
    require(std::ranges::all_of(match.stats().berth_arrivals, [](unsigned arrivals) { return arrivals > 0; }),
            "all five routings reach their own berth");
    require(match.stats().owned_arrivals[2] == 1 && match.score().totals[0] >= 150 &&
                match.stats().departures[2] >= 2,
            "owned delivery pays and its line replaces the cart");
    require(match.pickup_ready(0) && match.pickup_ready(1) && match.pickup_ready(2) && match.pickup_ready(3),
            "all pickup pedestals respawn");
    Match restarted(catalog, field);
    require(restarted.world().epoch() != world.epoch() && restarted.phase() == Phase::Deployment &&
                restarted.score().totals == std::array{0, 0},
            "new match resets roster epoch, score, and phase");
    for (auto value : match.stats().berth_arrivals)
        std::cout << "Berth arrivals " << value << '\n';
}

void test_bots(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    match.world().set_fast_forward(true);
    match.watch();
    advance(match, seconds(240));
    const auto &stats = match.stats();
    std::cout << "Bot hall exits " << stats.escapes[0] << ':' << stats.escapes[1] << ", escort contacts "
              << stats.bot_escorts[0] << ':' << stats.bot_escorts[1] << ", resources "
              << match.score().totals[0] << ':' << match.score().totals[1] << ", path failures "
              << match.world().stats().path_failures << '\n';
    for (const auto &failure : match.world().path_failure_details()) {
        const auto from = field.terrain.space().fermi(failure.from),
                   to = field.terrain.space().fermi(failure.admitted);
        std::cout << "Path detail " << failure.reason << " at tick " << failure.tick << " from " << from[0]
                  << ',' << from[1] << ',' << from[2] << " to " << to[0] << ',' << to[1] << ',' << to[2]
                  << '\n';
    }
    require(stats.escapes[0] >= 7 && stats.escapes[1] >= 7 && stats.bot_escorts[0] && stats.bot_escorts[1],
            "bots leave both halls and contest moving objectives");
    require(stats.respawns[0] + stats.respawns[1] > 0 &&
                match.score().totals[0] + match.score().totals[1] > 0,
            "scripted bot match includes combat, resurrection and scoring");
    require(!match.world().stats().path_failures,
            "scripted objective orders retain reachable native goals across both decks");
}

void probe_bots(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    world.set_fast_forward(true);
    match.watch();
    for (unsigned second = 1; second <= 65; ++second) {
        advance(match, seconds(1));
        if (second != 10 && second != 15 && second != 25 && second != 35 && second != 65)
            continue;
        std::cout << "Bot probe second " << second << " paths " << world.stats().path_failures
                  << " exits " << match.stats().escapes[0] << ':' << match.stats().escapes[1] << '\n';
        std::array<unsigned, 2> shown{};
        for (const auto body : world.actors()) {
            const auto *a = world.inspect(body);
            if (!a || (second != 65 && shown[a->faction]++ >= 3))
                continue;
            const auto p = space.fermi(a->position);
            const auto goal = space.valid(a->move_goal) ? space.fermi(a->move_goal) : std::array{0.,0.,0.};
            const auto order = a->tactical_order ? space.fermi(a->tactical_order->destination) : std::array{0.,0.,0.};
            std::cout << "  team " << a->faction << " p " << p[0] << ',' << p[1] << ',' << p[2]
                      << " moving " << a->moving << " airborne " << a->airborne << " failed " << a->path_failed
                      << " route " << a->route.size() << " goal " << goal[0] << ',' << goal[1] << ',' << goal[2]
                      << " order " << order[0] << ',' << order[1] << ',' << order[2];
            if (const auto report = world.actor_control_report(body))
                std::cout << " reason " << report->reason << " error " << report->error;
            if (second == 65) {
                const double radius = catalog.units.at(a->base).radius;
                const auto support = world.walking_surface(a->position, a->position, radius);
                std::cout << " support " << (support ? space.height(*support) : -999.);
            }
            std::cout << '\n';
        }
        std::cout << std::flush;
    }
}

void probe_covered(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    const auto &s = field.terrain.space();
    for (std::size_t k = 0; k < covered_routes.size(); ++k) {
        const auto &c = covered_routes[k];
        const auto aa = source_station(c.entrance[0], c.entrance[1]),
                   bb = source_station(c.exit[0], c.exit[1]);
        const auto a = s.from_fermi(aa[0], aa[1], source_height(c.entrance[2])),
                   b = s.from_fermi(bb[0], bb[1], source_height(c.exit[2]));
        std::cout << "Covered " << k << '\n';
        for (int i = -2; i <= 12; ++i) {
            const double t = i * .1;
            const auto p = s.exp(a, s.log(a, b) * t);
            const auto q = s.fermi(p);
            const auto floor = world.walking_surface(p, p, .53);
            std::cout << i << " target " << q[0] << ',' << q[1] << ',' << q[2] << " terrain "
                      << s.height(field.terrain.surface(p)) << " floor " << (floor ? s.height(*floor) : -999.)
                      << " clear " << world.position_clear(floor.value_or(p), .53) << " earth "
                      << field.terrain.solid_at(s.offset(p, 0., 1.7, 0.)) << '\n';
        }
    }
}

void probe_visible_surfaces(const Catalog &catalog, const Battlefield &field, bool verify = false) {
    World world(catalog, field.terrain, false, 2, std::span(field.props), false);
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    const auto trace = [&](const char *label, h3::Vec from, h3::Vec to) {
        const auto frame = space.frame(from);
        const auto local = [&](h3::Vec point) {
            const auto d = space.log(from, point);
            return std::array{space.dot(d, frame.east), space.dot(d, frame.up), space.dot(d, frame.north)};
        };
        const auto sub = [](auto a, auto b) { return std::array{a[0]-b[0], a[1]-b[1], a[2]-b[2]}; };
        const auto cross = [](auto a, auto b) {
            return std::array{a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
        };
        const auto dot = [](auto a, auto b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; };
        const auto direction = local(to);
        const auto intersect = [&](h3::Vec p, h3::Vec q, h3::Vec r) {
            const auto a = local(p), b = local(q), c = local(r), e1 = sub(b, a), e2 = sub(c, a);
            const auto h = cross(direction, e2);
            const double determinant = dot(e1, h);
            if (std::abs(determinant) < 1e-10) return -1.;
            const auto offset = sub(std::array{0., 0., 0.}, a);
            const double u = dot(offset, h) / determinant;
            const auto vdir = cross(offset, e1);
            const double v = dot(direction, vdir) / determinant, t = dot(e2, vdir) / determinant;
            return u >= 0. && v >= 0. && u + v <= 1. && t >= 0. && t <= 1. ? t : -1.;
        };
        std::size_t face_hits = 0, grid_hits = 0, grid_index = 0, nearest_grid = 0;
        double nearest = 2., face_nearest = 2.;
        for (const auto &face : terrain.excavation_faces()) {
            const double t = intersect(face[0], face[1], face[2]);
            if (t >= 0.) { ++face_hits; face_nearest = std::min(face_nearest, t); }
        }
        const auto a = space.fermi(from), b = space.fermi(to);
        for (const auto &grid : terrain.recipe().layout->surface_grids) {
            const auto chart = [&](const auto &p) {
                if (grid.axis == TerrainSurfaceAxis::Height) return std::array{p[0], p[1]};
                if (grid.axis == TerrainSurfaceAxis::East) return std::array{p[1], p[2]};
                return std::array{p[0], p[2]};
            };
            const auto ca = chart(a), cb = chart(b);
            const auto range = [](double first, double second, double origin, double step, unsigned count) {
                const double x = (first-origin)/step, y = (second-origin)/step;
                return std::array{std::clamp(int(std::floor(std::min(x,y)))-1, 0, int(count)-1),
                                  std::clamp(int(std::ceil(std::max(x,y)))+1, 0, int(count)-1)};
            };
            const auto ir = range(ca[0], cb[0], grid.a0, grid.da, grid.columns),
                       jr = range(ca[1], cb[1], grid.b0, grid.db, grid.rows);
            if (std::max(ca[0],cb[0]) < std::min(grid.a0, grid.a0+(grid.columns-1)*grid.da) ||
                std::min(ca[0],cb[0]) > std::max(grid.a0, grid.a0+(grid.columns-1)*grid.da) ||
                std::max(ca[1],cb[1]) < std::min(grid.b0, grid.b0+(grid.rows-1)*grid.db) ||
                std::min(ca[1],cb[1]) > std::max(grid.b0, grid.b0+(grid.rows-1)*grid.db)) { ++grid_index; continue; }
            for (int j = jr[0]; j < jr[1]; ++j) for (int i = ir[0]; i < ir[1]; ++i) {
                const auto mask = grid.cells[j * (grid.columns - 1) + i];
                if (!mask) continue;
                const auto vertex = [&](int x, int y) -> std::optional<h3::Vec> {
                    const auto sample = grid.samples[y * grid.columns + x];
                    if (sample == TerrainSurfaceGrid::missing) return {};
                    const double u = grid.a0+x*grid.da, v = grid.b0+y*grid.db,
                                 depth = grid.depth_origin+(sample & TerrainSurfaceGrid::value_mask)*grid.quantum;
                    double east = u, north = v, height = depth;
                    if (grid.axis == TerrainSurfaceAxis::East) { east = depth; north = u; height = v; }
                    if (grid.axis == TerrainSurfaceAxis::North) { east = u; north = depth; height = v; }
                    const auto base = space.from_fermi(east, north);
                    if (grid.axis == TerrainSurfaceAxis::Height && (sample & TerrainSurfaceGrid::follow_ground))
                        height = terrain.height(base);
                    return space.lift(base, height);
                };
                const std::array vertices{vertex(i,j), vertex(i+1,j), vertex(i+1,j+1), vertex(i,j+1)};
                const auto face = [&](unsigned bit, unsigned x, unsigned y, unsigned z) {
                    if (!(mask & bit) || !vertices[x] || !vertices[y] || !vertices[z]) return;
                    const double t = intersect(*vertices[x], *vertices[y], *vertices[z]);
                    if (t >= 0.) { ++grid_hits; if (t < nearest) { nearest = t; nearest_grid = grid_index; } }
                };
                face(1,0,1,2); face(2,0,2,3); face(4,0,1,3); face(8,1,2,3);
            }
            ++grid_index;
        }
        std::cout << label << " grid hits " << grid_hits << " nearest " << nearest << " grid " << nearest_grid
                  << ", excavation hits " << face_hits << " nearest " << face_nearest << '\n';
        return grid_hits + face_hits;
    };
    const auto point = [&](const std::array<double, 3> &p) {
        const auto q = source_station(p[0], p[1]);
        return space.from_fermi(q[0], q[1], source_height(p[2]));
    };
    for (std::size_t i = 0; i < covered_routes.size(); ++i) {
        const auto &route = covered_routes[i];
        const auto a = point(route.entrance), b = point(route.exit);
        const auto floor_a = world.walking_surface(a, a, .53), floor_b = world.walking_surface(b, b, .53);
        require(floor_a && floor_b, "surface probe needs both gallery floors");
        const auto hits = trace(("passage " + std::to_string(i)).c_str(),
                                space.offset(*floor_a, 0., 1.55, 0.),
                                space.offset(*floor_b, 0., 1.55, 0.));
        if (verify) require(!hits, "rendered terrain must leave the supported passage sightline open");
    }
    const auto water_hits = trace("bridge water", point({821.731, 385.805, 330.}), point({830., 389., 330.}));
    if (verify) require(!water_hits, "source-sampled bridge water must not be visually sealed above its bed");
}

} // namespace

int main(int argc, char **argv) {
    try {
        const std::filesystem::path root = argc > 1 ? argv[1] : ".";
        const auto catalog =
            load_catalog(root / "assets", {}, root / "src/modes/cinderlock/content", session_id);
        const LandscapeEvaluation landscape_scope(catalog.landscape_content);
        const Battlefield field(catalog);
        if (argc > 2 && std::string_view(argv[2]) == "--probe") {
            probe_covered(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--surface-probe") {
            probe_visible_surfaces(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--surface-check") {
            probe_visible_surfaces(catalog, field, true);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--approaches") {
            test_start_approaches(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--rails") {
            test_rail_walk(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--rails-probe") {
            probe_rail_profile(field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--respawns") {
            test_respawn_drops(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--liquids") {
            test_liquid_depths(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--geometry") {
            test_geometry(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--match") {
            test_match(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--bots") {
            test_bots(catalog, field);
            return 0;
        }
        if (argc > 2 && std::string_view(argv[2]) == "--bots-probe") {
            probe_bots(catalog, field);
            return 0;
        }
        bool success = true;
        const auto run = [&](const char *name, auto check) {
            try {
                check();
            } catch (const std::exception &error) {
                std::cerr << name << " - " << error.what() << '\n';
                success = false;
            }
        };
        run("Score rules", test_rules);
        run("Starting approaches", [&] { test_start_approaches(catalog, field); });
        run("Rendered passage sightlines", [&] { probe_visible_surfaces(catalog, field, true); });
        run("Rail traversal", [&] { test_rail_walk(catalog, field); });
        run("Resurrection drops", [&] { test_respawn_drops(catalog, field); });
        run("Water depth and swimming", [&] { test_liquid_depths(catalog, field); });
        run("Geometry", [&] { test_geometry(catalog, field); });
        run("Match lifecycle", [&] { test_match(catalog, field); });
        run("Scripted bots", [&] { test_bots(catalog, field); });
        if (!success)
            return 1;
        std::cout << "Cinderlock native geometry and match checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
