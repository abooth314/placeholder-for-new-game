#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool value, const char *message) {
    ++assertions;
    if (!value)
        throw std::runtime_error(message);
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain) {
    auto w = std::make_unique<World>(catalog, terrain, false);
    w->ai = w->combat = false;
    w->reinforce_rate = 0;
    return w;
}
h3::Vec local(const WorldObject &o, const h3::Space &h, double x, double y, double z) {
    return h.offset(o.position, x, y, z, o.yaw);
}
void steer(World &w, Handle body, const h3::Space &h, h3::Vec goal, double amount = 1.) {
    const auto a = w.inspect(body);
    require(a != nullptr, "jump movement retains live native body");
    const auto f = h.frame(a->position);
    const auto v = h.log(a->position, goal);
    const double x = h.dot(v, f.east), z = h.dot(v, f.north), n = std::hypot(x, z);
    w.player_intent(n > .03 ? PlayerIntent{x * amount / n, z * amount / n, false, false, {},
                                          std::atan2(x, z), amount < 1.}
                             : PlayerIntent{});
}
Handle stand(World &w, h3::Vec p) {
    const auto body = w.spawn("core:swordsman", 0, p);
    require(body && w.teleport(body, p) && w.possess(body),
            "jump fixture admits exact native supported body");
    return body;
}
void flat(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    const auto origin = t.surface(h3::origin());
    const auto body = stand(*w, origin), siege = w->spawn("core:catapult", 0);
    require(siege && !w->jump({}) && !w->jump(siege),
            "jump rejects stale identity and siege without capability");
    const double initial = h.height(w->inspect(body)->position);
    const auto narrow = w->queries().structure_narrow;
    require(w->jump(body) && w->inspect(body)->airborne && w->inspect(body)->vertical_speed > 0,
            "grounded native command applies positive authored jump impulse");
    require(!w->jump(body), "second command cannot provide another midair impulse");
    double apex = initial;
    int ticks = 0;
    while (ticks < 70 && w->inspect(body)->airborne) {
        require(!w->jump(body), "airborne command remains rejected until actual landing");
        w->step();
        ++ticks;
        const auto a = w->inspect(body);
        require(a && h3::valid(a->position), "jump preserves authoritative valid H3 position");
        require(a->values.velocity <= a->values.effective(Value::MoveSpeed) + 1e-6,
                "read-only horizontal velocity stays in native movement envelope");
        apex = std::max(apex, h.height(a->position));
    }
    const double impulse = c.units.at("core:swordsman").jump_speed;
    require(apex - initial > 1 && std::abs(apex - initial - impulse * impulse / 28) < .055,
            "native normal integration reaches canonical ballistic apex");
    require(ticks * limits::step > .8 && ticks * limits::step < 1.05 && !w->inspect(body)->airborne &&
                w->supported(w->inspect(body)->position, .58),
            "gravity returns to real support at canonical flight time");
    require(std::abs(h.height(w->inspect(body)->position) - initial) < .002,
            "flat landing returns to original surface");
    require(w->queries().structure_narrow == narrow,
            "flat jump does not narrow-test distant castles or trees");
    require(w->jump(body) && w->teleport(body, origin) && !w->inspect(body)->airborne &&
                w->inspect(body)->vertical_speed == 0 && h3::norm(w->inspect(body)->air_velocity) == 0,
            "landing restores jump and teleport discards airborne momentum");
    std::cout << "flat apex=" << apex - initial << " flight=" << ticks * limits::step << '\n';
}
void wall_ceiling(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    {
        auto w = quiet(c, t);
        const auto &castle = w->fortresses()[0].body;
        const auto body = stand(*w, local(castle, h, 7.7, 0, -7));
        require(w->jump(body), "wall fixture admits jump");
        const auto f = h.frame(castle.position, castle.yaw);
        for (int tick = 0; tick < 65; ++tick) {
            steer(*w, body, h, local(castle, h, 11, 0, -7));
            w->step();
            const auto a = w->inspect(body);
            require(a && h3::dot(h.log(castle.position, a->position), f.east) < 7.99,
                    "full swept airborne body cannot tunnel through castle wall");
        }
        require(!w->inspect(body)->airborne, "pushing wall does not suspend actor in flight");
    }
    {
        auto w = quiet(c, t);
        const auto &castle = w->fortresses()[0].body;
        const auto body = stand(*w, local(castle, h, 0, 0, -2.2));
        const double initial = h.height(w->inspect(body)->position);
        require(w->jump(body), "ceiling fixture admits command before physical head contact");
        double apex = initial;
        bool cut = false;
        for (int tick = 0; tick < 65; ++tick) {
            w->step();
            const auto a = w->inspect(body);
            require(a != nullptr, "head contact preserves actor lifecycle");
            apex = std::max(apex, h.height(a->position));
            cut |= a->airborne && a->vertical_speed <= 0 && tick < 10;
        }
        require(cut && apex - initial > .25 && apex - initial < 1.05,
                "ceiling cuts upward speed before free apex");
        require(!w->inspect(body)->airborne && w->supported(w->inspect(body)->position, .58) &&
                    h.height(w->inspect(body)->position) < initial + .03,
                "head bonk returns below upper storey without floor snapping");
    }
}
void terrain_wall(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    // The actual native ridge rises toward Fermi (13,16). Locate its legal
    // approach without duplicating the terrain height/slope evaluator.
    double edge = 0;
    for (double x = 4; x < 11; x += .05) {
        const auto p = h.from_fermi(x, 16);
        if (t.legal(p) && !t.legal(h.from_fermi(x + .05, 16))) {
            edge = x;
            break;
        }
    }
    require(edge > 4, "native ridge fixture has a legal approach adjoining a steep terrain wall");
    const auto start = t.surface(h.from_fermi(edge - .8, 16));
    const auto goal = t.surface(h.from_fermi(13, 16));
    require(t.height(goal) - t.height(start) > 4,
            "terrain fixture is a real ridge taller than the native jump apex");
    const auto body = stand(*w, start);
    require(w->set_value(body, Value::MoveSpeed, 12),
            "ridge fixture uses a validated faster native movement speed");
    for (int tick = 0; tick < 10 && h.fermi(w->inspect(body)->position)[0] < edge - .3; ++tick) {
        steer(*w, body, h, goal);
        w->step();
    }
    const auto beginning = w->inspect(body);
    require(beginning && h.fermi(beginning->position)[0] >= edge - .4 && beginning->values.velocity > 3,
            "actual possessed ground movement primes momentum at the steep approach");
    const double initial_height = h.height(beginning->position);
    const double initial_x = h.fermi(beginning->position)[0];
    require(w->jump(body), "ridge approach admits one normal native jump");
    double highest = initial_height, farthest = initial_x;
    bool blocked_ascending = false;
    int airborne_ticks = 0;
    for (int tick = 0; tick < 45; ++tick) {
        const auto previous = w->inspect(body);
        if (!previous)
            break;
        steer(*w, body, h, goal);
        w->step();
        const auto actor = w->inspect(body);
        require(actor != nullptr, "landing against an uphill ridge does not cause an artificial death");
        require(h.height(actor->position) >= t.height(actor->position) - 1e-5,
                "every published airborne position stays outside native solid terrain");
        highest = std::max(highest, h.height(actor->position));
        farthest = std::max(farthest, h.fermi(actor->position)[0]);
        if (actor->airborne) {
            ++airborne_ticks;
            const auto f = h.frame(actor->position);
            const auto toward = h.log(actor->position, goal);
            const double east = h.dot(toward, f.east), north = h.dot(toward, f.north);
            const double forward_speed = (east * h.dot(actor->air_velocity, f.east) +
                                          north * h.dot(actor->air_velocity, f.north)) / std::hypot(east, north);
            blocked_ascending |= actor->vertical_speed > 0 && forward_speed < 1;
        } else
            break;
    }
    require(airborne_ticks > 0 && blocked_ascending,
            "ascending native sweep treats the uphill terrain face as a wall before landing");
    const double impulse = c.units.at("core:swordsman").jump_speed;
    require(highest <= initial_height + impulse * impulse / 28 + .06 && farthest < initial_x + 2.5,
            "terrain side contact cannot promote feet onto the ridge or create extra jump height");
    for (const auto &corpse : w->corpses())
        require(h.height(corpse.position) >= t.height(corpse.position) - 1e-5,
                "existing steep-slope death policy records contact above the solid terrain");
}
void platforms(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    const auto found = std::find_if(w->objects().begin(), w->objects().end(),
                                    [](const WorldObject &o) { return o.base == "core:stepping_ruin"; });
    require(found != w->objects().end() && found->walk_surfaces.size() >= 3,
            "jump-only cover is a real authored native structure");
    const auto &ruin = *found;
    auto floors = ruin.walk_surfaces;
    std::sort(floors.begin(), floors.end(),
              [](const WalkSurface &a, const WalkSurface &b) { return a.center[1] < b.center[1]; });
    const auto body = stand(*w, t.surface(local(ruin, h, -3.4, 0, 0)));
    auto goal = [&](std::size_t i) {
        const auto &s = floors[i];
        return local(ruin, h, s.center[0], s.center[1], s.center[2]);
    };
    const double initial = h.height(w->inspect(body)->position);
    for (int tick = 0; tick < 35; ++tick) {
        steer(*w, body, h, goal(0));
        w->step();
    }
    require(h.height(w->inspect(body)->position) - initial < .25 &&
                h.dist(w->inspect(body)->position, goal(0)) > .7,
            "ordinary ground walking cannot climb jump-only low cover");
    for (std::size_t level = 0; level < 3; ++level) {
        const double previous = h.height(w->inspect(body)->position);
        steer(*w, body, h, goal(level));
        require(w->jump(body), "supported block restores native jump admission");
        int ticks = 0;
        do {
            steer(*w, body, h, goal(level));
            w->step();
            require(w->inspect(body) != nullptr, "raised-cover traversal retains live body");
        } while (++ticks < 100 && w->inspect(body)->airborne);
        const auto a = w->inspect(body);
        if (a && (a->airborne || h.dist(a->position, goal(level)) >= .95))
            std::cerr << "jump level=" << level << " ticks=" << ticks
                      << " distance=" << h.dist(a->position, goal(level))
                      << " height=" << h.height(a->position) << " airborne=" << a->airborne << '\n';
        require(!a->airborne && w->supported(a->position, .58) && h.dist(a->position, goal(level)) < .95 &&
                    h.height(a->position) - previous > .4,
                "air control lands on next real raised support top");
        for (int tick = 0; tick < 20 && h.dist(w->inspect(body)->position, goal(level)) > .2; ++tick) {
            steer(*w, body, h, goal(level));
            w->step();
        }
        w->player_intent({});
    }
    require(h.height(w->inspect(body)->position) - initial > 1.85,
            "three independent jumps provide meaningful upper-floor access");
}
void bench(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    const auto found = std::find_if(w->objects().begin(), w->objects().end(),
                                    [](const WorldObject &o) { return o.base == "core:house"; });
    require(found != w->objects().end(), "bench fixture uses the authored village house");
    const auto &house = *found;
    const auto at = [&](double x, double y) { return local(house, h, x, y, -2.65); };
    const auto body = stand(*w, at(.8, .11));
    const auto radius = c.units.at("core:swordsman").radius;
    const double health = w->inspect(body)->values.health();
    require(w->jump(body), "normal jump from house floor is admitted");
    for (int tick = 0; tick < 35 && w->inspect(body) && w->inspect(body)->airborne; ++tick) {
        steer(*w, body, h, at(2.85, .615));
        w->step();
    }
    const auto *actor = w->inspect(body);
    if (actor && (actor->airborne || h.dist(actor->position, at(2.85, .615)) >= .7)) {
        const auto f = h.frame(house.position, house.yaw);
        const auto delta = h.log(house.position, actor->position);
        std::cerr << "Bench jump " << (h.spherical() ? "S3" : "H3") << " position="
                  << h.dot(delta, f.east) << ',' << h.dot(delta, f.up) << ',' << h.dot(delta, f.north)
                  << " vertical=" << actor->vertical_speed << '\n';
    }
    require(actor && !actor->airborne && actor->vertical_speed == 0 && w->supported(actor->position, radius) &&
                h.dist(actor->position, at(2.85, .615)) < .7,
            "descending feet settle on the bench seat with zero fall speed");
    const auto settled = actor->position;
    w->player_intent({});
    for (int tick = 0; tick < 75; ++tick)
        w->step();
    actor = w->inspect(body);
    require(actor && !actor->airborne && h.dist(actor->position, settled) < 1e-5 && actor->values.health() == health,
            "standing on the bench holds a stable support with no fall damage");
    for (int tick = 0; tick < 30; ++tick) {
        steer(*w, body, h, at(3.47, .615), .32);
        w->step();
    }
    actor = w->inspect(body);
    require(actor && !actor->airborne && h.dist(actor->position, at(3.47, .615)) < .13 &&
                h.dist(settled, actor->position) > .3,
            "slow possessed movement walks along the narrow seat after landing");
    bool departed = false;
    for (int tick = 0; tick < 90; ++tick) {
        steer(*w, body, h, at(.6, .11));
        w->step();
        actor = w->inspect(body);
        require(actor && actor->values.health() == health &&
                    !object_overlap(house, h, actor->position, radius, 1.9),
                "walking off the bench keeps the body clear and avoids phantom impact damage");
        departed |= actor->airborne;
        if (h.dist(actor->position, at(.6, .11)) < .14)
            break;
    }
    require(departed && actor && !actor->airborne && h.dist(actor->position, at(.6, .11)) < .14 &&
                w->jump(body),
            "walk-off crosses the edge, lands on the floor and restores jump");

    require(w->teleport(body, at(2.04, .615)), "bench top admits a supported second pass");
    departed = false;
    for (int tick = 0; tick < 75; ++tick) {
        if (!departed)
            steer(*w, body, h, at(.6, .11), .3);
        else
            w->player_intent({});
        w->step();
        actor = w->inspect(body);
        require(actor && actor->values.health() == health, "a released slow walk-off stays safe");
        if (departed && !actor->airborne)
            break;
        departed |= actor->airborne;
    }
    require(departed && actor && !actor->airborne && w->supported(actor->position, radius) &&
                h.height(actor->position) < h.height(settled) - .4,
            "releasing a slow walk as the feet leave the bench lets the body clear the edge and land");

    require(w->teleport(body, at(2.04, .615)), "bench top admits an edge reversal pass");
    departed = false;
    for (int tick = 0; tick < 65; ++tick) {
        steer(*w, body, h, departed ? at(2.5, .615) : at(.6, .11), .3);
        w->step();
        actor = w->inspect(body);
        require(actor && actor->values.health() == health, "turning back at the bench edge is safe");
        if (departed && !actor->airborne)
            break;
        departed |= actor->airborne;
    }
    require(departed && actor && !actor->airborne && w->supported(actor->position, radius) &&
                std::abs(h.height(actor->position) - h.height(settled)) < .02,
            "changing direction at the lip can recover the same seat support");
}
void stair_jumps(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    const auto &keep = w->fortresses().front().body;
    const auto &ramp = keep.walk_surfaces.front();
    require(ramp.material == AcousticMaterial::Stairs && ramp.rise_z < 0,
            "stair fixture uses the keep's authored main flight");
    auto at = [&](double fraction) {
        const double z = ramp.half[2] * fraction;
        return local(keep, h, ramp.center[0], ramp.center[1] + ramp.rise_z * z, ramp.center[2] + z);
    };
    const auto uphill = at(-.72);
    const auto body = stand(*w, at(.23));
    const double radius = c.units.at("core:swordsman").radius;
    const double health = w->inspect(body)->values.health();
    const std::array attempts{std::pair{-.96, 0.}, std::pair{.23, 0.}, std::pair{.23, -1.}, std::pair{.23, 1.}};
    for (const auto [fraction, direction] : attempts) {
        const auto start = at(fraction);
        w->player_intent({});
        require(w->teleport(body, start) && w->jump(body), "native jump is admitted on a supported tread");
        double apex = h.height(start);
        for (int tick = 0; tick < 60 && w->inspect(body)->airborne; ++tick) {
            if (direction != 0)
                steer(*w, body, h, at(direction * .72), .55);
            w->step();
            apex = std::max(apex, h.height(w->inspect(body)->position));
        }
        const auto *actor = w->inspect(body);
        require(apex > h.height(start) + .6 && !actor->airborne && actor->vertical_speed == 0 &&
                    w->supported(actor->position, radius) && actor->values.health() == health,
                "jumping on a stair clears the treads and lands on usable support");
        if (direction == 0)
            require(h.dist(actor->position, start) < .03, "a stationary jump returns to the same stair footing");
    }
    for (int tick = 0; tick < 100 && h.dist(w->inspect(body)->position, uphill) > .18; ++tick) {
        steer(*w, body, h, uphill);
        w->step();
    }
    require(h.dist(w->inspect(body)->position, uphill) <= .18 && w->jump(body),
            "the actor can climb and jump again after landing on stairs");
}

void building_stair_landings(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const double radius = catalog.units.at("core:swordsman").radius;
    Handle body;
    const auto check = [&](const WorldObject &object) {
        const auto flights = catalog.visuals.at(object.base).surfaces.size();
        for (std::size_t i = 0; i < flights; ++i) {
            const auto &ramp = object.walk_surfaces[i];
            if (ramp.rise_z == 0)
                continue;
            const auto at = [&](double progress, double side = 0) {
                const double z = std::copysign(ramp.half[2], ramp.rise_z) * progress;
                return local(object, h, ramp.center[0] + side * ramp.half[0],
                             ramp.center[1] + ramp.rise_z * z, ramp.center[2] + z);
            };
            const auto check_flight = [&](bool passed, const char *message) {
                if (!passed)
                    std::cerr << object.base << " flight " << i + 1 << " in " << terrain.recipe().name << '\n';
                require(passed, message);
            };
            for (const auto &[progress, side, uphill] : {std::array{-.44, 0., 0.}, std::array{-.44, 0., 1.},
                                                         std::array{.31, -.38, 0.}, std::array{.31, .38, 0.}}) {
                const auto start = at(progress, side);
                if (!world->position_clear(start, radius, body)) {
                    check_flight(side != 0, "the center of each stair has standing clearance");
                    continue;
                }
                world->player_intent({});
                if (!body)
                    body = stand(*world, start);
                else
                    check_flight(world->teleport(body, start), "stage the actor on the authored stair");
                const double health = world->inspect(body)->values.health();
                check_flight(world->jump(body), "jump from a supported tread");
                for (int tick = 0; tick < 75 && world->inspect(body)->airborne; ++tick) {
                    if (uphill)
                        steer(*world, body, h, at(.83), .55);
                    world->step();
                }
                world->player_intent({});
                const auto *actor = world->inspect(body);
                const bool stable = actor && !actor->airborne && world->supported(actor->position, radius) &&
                                    actor->values.health() == health && h.height(actor->position) >= h.height(start) - .035;
                if (!stable && actor)
                    std::cerr << "start progress " << progress << ", side " << side << ", steering " << uphill
                              << ", height change " << h.height(actor->position) - h.height(start) << '\n';
                check_flight(stable, "jump from stairs regains support without sliding downhill or taking damage");
                const auto landing = actor->position;
                for (int tick = 0; tick < 8; ++tick)
                    world->step();
                check_flight(h.dist(landing, world->inspect(body)->position) < .015 &&
                                 !world->inspect(body)->airborne,
                             "the character holds their footing after letting go of movement");
                for (int tick = 0; tick < 170 && h.dist(world->inspect(body)->position, at(.82)) > .24; ++tick) {
                    steer(*world, body, h, at(.82));
                    world->step();
                }
                check_flight(h.dist(world->inspect(body)->position, at(.82)) <= .24 &&
                                 !world->inspect(body)->airborne,
                             "the character can continue up the stair after landing");
            }
        }
    };
    check(world->fortresses().front().body);
    for (const auto id : {"core:castle_cellar", "core:hearth_inn", "core:watchtower", "core:wayhouse",
                           "core:frontier_hall", "core:caravan_lodge"}) {
        const auto object = std::ranges::find(world->objects(), id, &WorldObject::base);
        require(object != world->objects().end(), "shipped multi-level building is present in the jump fixture");
        check(*object);
    }
}

void blocked_descent(Catalog catalog, const Terrain &t) {
    // Deliberately omit the bench support to exercise the response to a solid
    // collider with no walk surface, independent of the authored furniture fix.
    auto &parts = catalog.visuals.at("core:house").parts;
    for (auto &part : parts)
        if (part.material == AcousticMaterial::Furniture)
            part.walkable = false;
    auto w = quiet(catalog, t);
    const auto &h = t.space();
    const auto house = std::find_if(w->objects().begin(), w->objects().end(),
                                    [](const WorldObject &o) { return o.base == "core:house"; });
    require(house != w->objects().end(), "blocked descent uses a real unmarked collider");
    const auto floor = local(*house, h, .8, .11, -2.65);
    const auto body = stand(*w, floor);
    const double health = w->inspect(body)->values.health();
    w->release();
    for (const bool possessed : {false, true}) {
        if (possessed)
            require(w->possess(body), "possess the same body for the unmarked support test");
        require(w->relocate_actor(body, local(*house, h, 2.85, 1.43, -2.65)),
                "release the actor over the solid bench from rest");
        for (int tick = 0; tick < 90; ++tick)
            w->step();
        const auto *actor = w->inspect(body);
        require(actor && !actor->airborne && actor->contact_support && actor->vertical_speed == 0 && w->jump(body),
                "an unmarked solid underfoot restores jump for either controller");
    }
    for (int tick = 0; tick < 100 && w->inspect(body)->airborne; ++tick)
        w->step();
    require(w->inspect(body)->contact_support, "the next landing restores the same physical footing");
    for (int tick = 0; tick < 100 && h.dist(w->inspect(body)->position, floor) > .12; ++tick) {
        steer(*w, body, h, floor, .45);
        w->step();
    }
    const auto *actor = w->inspect(body);
    if (actor && (actor->airborne || actor->contact_support || h.dist(actor->position, floor) >= .14 ||
                  actor->values.health() != health)) {
        const auto frame = h.frame(house->position, house->yaw);
        const auto p = h.log(house->position, actor->position);
        std::cerr << "Unmarked bench contact: local=" << h.dot(p, frame.east) << ',' << h.dot(p, frame.up)
                  << ',' << h.dot(p, frame.north) << " to floor=" << h.dist(actor->position, floor)
                  << " airborne=" << actor->airborne << " contact=" << actor->contact_support
                  << " stepping off=" << actor->stepping_off << " health=" << actor->values.health() << '\n';
    }
    require(actor && !actor->airborne && !actor->contact_support && h.dist(actor->position, floor) < .14 &&
                actor->values.health() == health,
            "slow walking clears a solid ledge and lands without storing an earlier impact");
}
void forge_contacts(const Catalog &catalog, const Terrain &terrain) {
    auto w = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const auto forge = std::find_if(w->objects().begin(), w->objects().end(),
                                    [](const WorldObject &o) { return o.base == "core:river_forge"; });
    require(forge != w->objects().end(), "Combat Arena reproduces the reported forge geometry");
    const double radius = catalog.units.at("core:infiltrator").radius;
    // Replay just above the reported contacts of actors 18, 22 and 24.
    const std::array contacts{h.from_fermi(26.867446295, 4.156810899, 4.369684592),
                              h.from_fermi(26.581161790, 5.341516897, 4.051031295),
                              h.from_fermi(25.887856569, 8.393174640, 5.012322461)};
    std::array<Handle, contacts.size()> bodies{};
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto p = contacts[i];
        bodies[i] = w->spawn("core:infiltrator", 0);
        require(bodies[i] && w->relocate_actor(bodies[i], h.exp(p, h.up(p) * .05)),
                "start a bot immediately above each reported contact");
    }
    const auto health = w->inspect(bodies.front())->values.health();
    auto on_ground = [&](Handle body) {
        const auto *actor = w->inspect(body);
        return actor && !actor->airborne && !actor->contact_support && actor->values.health() == health &&
               h.dist(actor->position, terrain.surface(actor->position)) < 1e-5 &&
               w->supported(actor->position, radius);
    };
    for (int tick = 0; tick < 60; ++tick) {
        w->step();
        for (const auto body : bodies) {
            const auto *actor = w->inspect(body);
            require(actor && !object_body_overlap(*forge, h, actor->position, radius, 1.9, true),
                    "sliding off the wall and foundation preserves full body clearance");
        }
    }
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const auto *actor = w->inspect(bodies[i]);
        if (!on_ground(bodies[i]) && actor)
            std::cerr << "Forge contact " << i << ": height=" << h.height(actor->position)
                      << " terrain=" << terrain.height(actor->position) << " airborne=" << actor->airborne
                      << " contact=" << actor->contact_support << " health=" << actor->values.health() << '\n';
        require(on_ground(bodies[i]), "bots slide onto usable ground without input or fall damage");
    }

    const auto body = bodies[1];
    const auto p = contacts[1];
    require(w->possess(body) && w->relocate_actor(body, h.exp(p, h.up(p) * .05)),
            "replay the foundation lip while possessed");
    for (int tick = 0; tick < 60 && !on_ground(body); ++tick) {
        steer(*w, body, h, local(*forge, h, -.83, 0, -3));
        w->step();
    }
    require(on_ground(body) && w->jump(body),
            "holding into the forge lip still lands on clear ground and restores jump");
}
void forge_foundation_jumps(const Catalog &catalog, const Terrain &terrain) {
    auto w = quiet(catalog, terrain);
    const auto &h = terrain.space();
    // These launch positions hung during repeated bot jumps. The grounded
    // body has the usual step clearance beside the shallow foundation.
    const std::array starts{h.from_fermi(15.81793504, 2.48188428), h.from_fermi(15.55995581, 5.05508234),
                            h.from_fermi(26.16081367, 8.10459224), h.from_fermi(25.99660135, 6.79075465)};
    const auto body = w->spawn("core:infiltrator", 0);
    require(static_cast<bool>(body), "spawn a body for repeated foundation jumps");
    for (const bool possessed : {false, true}) {
        if (possessed)
            require(w->possess(body), "possess the same body for the foundation jumps");
        for (const auto at : starts) {
            const auto start = terrain.surface(at);
            require(w->teleport(body, start) && w->jump(body), "the ground beside a low slab admits a jump");
            const double initial_height = h.height(start);
            double apex = initial_height;
            for (int tick = 0; tick < 65 && w->inspect(body)->airborne; ++tick) {
                w->step();
                apex = std::max(apex, h.height(w->inspect(body)->position));
            }
            const auto *actor = w->inspect(body);
            require(apex > initial_height + .8 && !actor->airborne && actor->vertical_speed == 0 &&
                        actor->values.health() == actor->values.effective(Value::MaxHealth),
                    "a jump beside the foundation gains height and returns to safe footing");
        }
    }
}
void actor_drop(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &space = t.space();
    const auto floor = t.surface(h3::origin());
    const auto blocker = w->spawn("core:swordsman", 0, floor);
    require(blocker && w->teleport(blocker, floor), "actor landing fixture puts a stationary body below the drop");
    const auto jumper = stand(*w, t.surface(space.offset(floor, -3, 0, 0)));
    const double radius = c.units.at("core:swordsman").radius;
    const double health = w->inspect(jumper)->values.health();
    const auto drop = space.lift(space.ground(floor), space.height(floor) + 3);
    for (const bool possessed : {true, false}) {
        if (!possessed)
            w->release();
        require(w->relocate_actor(jumper, drop), "release the jumper directly over the other actor with no input");
        bool settled = false;
        for (int tick = 0; tick < 90; ++tick) {
            w->step();
            const auto *a = w->inspect(jumper);
            const auto *b = w->inspect(blocker);
            require(a && b && a->values.health() == health &&
                        !bodies_overlap(space, a->position, radius, 1.9, b->position, radius, 1.9),
                    "falling into an actor preserves body clearance and health");
            require(!a->contact_support, "another actor cannot ground a falling body");
            if (!a->airborne) {
                settled = w->supported(a->position, radius);
                break;
            }
            require(!w->jump(jumper), "actor contact does not restore the jump in midair");
        }
        require(settled && w->jump(jumper), "the clear side of a stationary actor leads to real footing");
        require(space.dist(w->inspect(blocker)->position, floor) < 1e-6,
                "the descending actor slides aside without moving the blocker");
    }
}
void falling(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &h = t.space();
    const auto &castle = w->fortresses()[0];
    const auto body = stand(*w, local(castle.body, h, -8.1, 5.6, 1.5));
    const double health = w->inspect(body)->values.health();
    require(w->kill(castle.handle), "native ruin removes real supporting battlement");
    for (int tick = 0; tick < 100; ++tick) {
        w->step();
        const auto a = w->inspect(body);
        require(a != nullptr, "bounded battlement fall survives normal native landing damage");
        if (tick > 0 && !a->airborne)
            break;
    }
    const auto a = w->inspect(body);
    require(a && !a->airborne && w->supported(a->position, .58) && a->values.health() == health,
            "ordinary battlement fall finishes on real ground without damage");
}
void terminal_velocity(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &space = t.space();
    const auto floor = t.surface(h3::origin());
    const auto body = stand(*w, floor);
    require(w->set_actor_value(body, Value::MaxHealth, 1000), "terminal velocity fixture has room for damage");
    for (const double drop : {2.5, 6., 7.99, 8.01, 12., 20., 50., 70.}) {
        require(w->set_actor_value(body, Value::HealthCurrent, 1000) &&
                    w->relocate_actor(body, space.lift(space.ground(floor), space.height(floor) + drop)),
                "fall fixture releases the same actor from rest");
        bool settled = false, capped = false;
        for (int tick = 1; tick <= 160; ++tick) {
            const auto before = w->inspect(body)->position;
            w->step();
            const auto *actor = w->inspect(body);
            require(actor, "impact-speed fixture survives to report damage");
            if (!actor->airborne) {
                settled = true;
                break;
            }
            const double expected = std::min(30., 14 * tick * limits::step);
            require(std::abs(actor->vertical_speed + expected) < 1e-8,
                    "vertical velocity accelerates at gravity and stays at terminal");
            if (capped)
                require(std::abs(space.height(before) - space.height(actor->position) - 30 * limits::step) < 1e-8,
                        "terminal descent covers the same physical height per tick");
            capped |= expected == 30;
        }
        const double damage = 1000 - w->inspect(body)->values.health();
        const double alignment = space.dot(space.up(floor), t.surface_normal(floor));
        const double expected = .18 * std::max(0., std::min(900., 28 * drop) * alignment * alignment - 224);
        require(settled && capped == (drop >= 50) && std::abs(damage - expected) < .02,
                "landing debits the measured speed and two terminal drops cause equal damage");
    }
}
void ragdoll_landing(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &space = t.space();
    const auto floor = t.surface(h3::origin());
    const auto body = stand(*w, floor);
    require(w->relocate_actor(body, space.lift(space.ground(floor), space.height(floor) + 3)),
            "ragdoll starts above a real terrain support");
    for (int tick = 0; tick < 12; ++tick)
        w->step();
    require(w->inspect(body)->vertical_speed < -5 && w->kill(body) && !w->inspect(body) &&
                w->corpses().size() == 1 && w->corpses().front().ragdoll,
            "a death during a fall transfers directly to an articulated corpse");
    const auto &corpse = w->corpses().front();
    const auto initial = corpse.ragdoll->joints[Ragdoll::Pelvis].position;
    require(space.dot(corpse.ragdoll->joints[Ragdoll::Pelvis].velocity, space.up(initial)) < -4,
            "corpse inherits incoming fall momentum");
    bool bent = false, toppled = false;
    for (int tick = 0; tick < 110; ++tick) {
        w->step();
        const auto &joints = corpse.ragdoll->joints;
        const auto pelvis = joints[Ragdoll::Pelvis].position;
        for (const auto &joint : joints)
            require(space.valid(joint.position) && !t.solid_at(joint.position, -.005) &&
                        space.dist(pelvis, joint.position) < 2.5,
                    "linked limbs stay finite, nearby and above native solid terrain");
        const auto knee = joints[Ragdoll::RightKnee].position;
        const auto thigh = space.unit(space.log(knee, joints[Ragdoll::RightHip].position));
        const auto shin = space.unit(space.log(knee, joints[Ragdoll::RightFoot].position));
        bent |= space.dot(thigh, shin) > -.95;
        const auto pose = ragdoll_pose(space, corpse, .5);
        const auto &trunk = pose[bone_index(RagdollBone::Torso)];
        toppled |= std::abs(space.dot(trunk.frame.up, space.up(trunk.position))) < .5;
    }
    const auto rest = corpse.ragdoll->joints[Ragdoll::Pelvis].position;
    require(bent && toppled && corpse.ragdoll->asleep && space.height(initial) - space.height(rest) > 2,
            "body falls, bends at its knees, and settles into a sleeping pose");
    for (int tick = 0; tick < 80; ++tick)
        w->step();
    require(w->corpses().empty(), "sleeping body still expires after the corpse lifetime");
}
void ragdoll_upper_floor(const Catalog &c, const Terrain &t) {
    auto w = quiet(c, t);
    const auto &space = t.space();
    const auto &keep = w->fortresses()[0].body;
    const auto floor = local(keep, space, 0, 3.6, -4.2);
    const auto body = stand(*w, floor);
    const auto from = space.offset(floor, -2, 0, 0, keep.yaw);
    require(w->damage_actor(body, 100000, -1, from) && w->corpses().front().ragdoll,
            "fatal impact publishes a real ragdoll on the upper hall");
    const auto &ragdoll = *w->corpses().front().ragdoll;
    const auto start = ragdoll.joints[Ragdoll::Pelvis].position;
    for (int tick = 0; tick < 38; ++tick)
        w->step();
    const auto pelvis = ragdoll.joints[Ragdoll::Pelvis].position;
    require(space.height(pelvis) < space.height(start) - .3 &&
                space.height(pelvis) > t.height(pelvis) + 2.7,
            "ragdoll drops onto the authored upper floor and stays above the ground below it");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto c = load_catalog(root / "assets", root / "user");
        auto recipe = c.maps[0];
        // Fixed wall, ceiling and drop heights exercise the ballistic limits.
        recipe.keep_scale = 1;
        Terrain t(recipe, 8147);
        flat(c, t);
        wall_ceiling(c, t);
        auto ridge_recipe = c.maps[0];
        ridge_recipe.radius = 90;
        ridge_recipe.area_scale = 4;
        ridge_recipe.keep_scale = 1;
        ridge_recipe.rolling_hills = false; // The old steep ridge is deliberate in this collision fixture.
        ridge_recipe.keep_ring_fraction = 0;
        terrain_wall(c, Terrain(ridge_recipe, 8147));
        platforms(c, t);
        bench(c, t);
        stair_jumps(c, t);
        building_stair_landings(c, Terrain(c.maps[0], 8147, 48, 41));
        blocked_descent(c, t);
        const auto arena = load_catalog(root / "assets", root / "user", root / "assets" / "arena");
        const auto arena_map = std::find_if(arena.maps.begin(), arena.maps.end(),
                                            [](const MapRecipe &map) { return map.id == "arena:combat"; });
        require(arena_map != arena.maps.end(), "Combat Arena is available for the forge regression");
        const Terrain arena_terrain(*arena_map, 8153, 62.67113556396368);
        forge_contacts(arena, arena_terrain);
        forge_foundation_jumps(arena, arena_terrain);
        actor_drop(c, t);
        auto spherical_house = c.maps[0];
        spherical_house.geometry = h3::Geometry::Spherical;
        spherical_house.closed_ground = true;
        spherical_house.curvature_radius = 96;
        const Terrain spherical_terrain(spherical_house, 8147, 96, 41);
        bench(c, spherical_terrain);
        stair_jumps(c, spherical_terrain);
        actor_drop(c, spherical_terrain);
        falling(c, t);
        terminal_velocity(c, t);
        ragdoll_landing(c, t);
        ragdoll_upper_floor(c, t);
        const auto sphere = std::find_if(c.maps.begin(), c.maps.end(), [](const MapRecipe &map) {
            return map.closed_ground;
        });
        require(sphere != c.maps.end(), "ragdoll fixture has a closed spherical map");
        ragdoll_landing(c, Terrain(*sphere, 8147, 48, 41));
        std::cout << "PASS jumping (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL jumping: " << e.what() << '\n';
        return 1;
    }
}
