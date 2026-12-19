#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <set>
#include <stdexcept>

using namespace curved;
namespace {
void require(bool good, const char *why) {
    if (!good)
        throw std::runtime_error(why);
}
void near(double actual, double expected, double tolerance, const char *why) {
    require(std::isfinite(actual) && std::abs(actual - expected) < tolerance, why);
}
std::unique_ptr<World> quiet(const Catalog &c, const Terrain &t) {
    auto world = std::make_unique<World>(c, t, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    return world;
}
Handle stand(World &world, const char *base, int faction, h3::Vec point) {
    const auto body = world.spawn(base, faction, point);
    require(body && world.teleport(body, point), "fixture reaches an exact supported point");
    return body;
}
void verify_map(const Terrain &terrain) {
    const auto &h = terrain.space();
    const double baseline = h.radius() * std::sinh(47. / h.radius());
    near(terrain.ground_area(), 24 * std::numbers::pi * baseline * baseline, 1e-6,
         "authored battlefield disk has six times the reference intrinsic area");
    const int home = terrain.component(terrain.homes()[0]);
    for (const auto id : terrain.homes())
        require(terrain.component(id) == home, "every keep remains in a connected native terrain component");
    for (int i = 0; i < 8; ++i) {
        const auto p = terrain.surface(h.point(terrain.playable_radius() - 4, i * .74 + .13));
        if (!terrain.legal(p))
            continue;
        const auto &node = terrain.nodes()[terrain.nearest(p, home)];
        require(h.dist(node.point, p) < 5, "expanded rim retains metre-scale native route sampling");
    }
    // The bound must keep true native neighbors at the much higher boosts
    // used by the new maps, regardless of their normal height.
    for (const double radial : {0., 90., terrain.playable_radius() - 2}) {
        const auto p = h.point(radial, .7, 5);
        const auto bounds = h.chart_window(p, 8);
        const auto frame = h.frame(p);
        for (int i = 0; i < 64; ++i) {
            const double yaw = i * 2 * std::numbers::pi / 64;
            const auto q = h.exp(p, frame.east * (8 * std::sin(yaw)) + frame.north * (8 * std::cos(yaw)));
            const auto k = h.chart(q);
            require(bounds[0] <= k[0] && k[0] <= bounds[1] && bounds[2] <= k[1] && k[1] <= bounds[3],
                    "tight projected windows retain native neighbors at the map rim");
        }
    }
}
void outer_bridge(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    require(std::count_if(world->objects().begin(), world->objects().end(),
                          [](const auto &o) { return o.base == "core:bridge"; }) == 21,
            "all inner and outer crossings have real visible bridge structures");
    for (double v : {91., -91., 57., -57.}) {
        const auto a = terrain.surface(h.from_fermi(-27, v)), b = terrain.surface(h.from_fermi(-13, v));
        if (!terrain.sample(h.from_fermi(-20, v)).bridge || !world->position_clear(a, .58) ||
            !world->position_clear(b, .58))
            continue;
        const auto actor = stand(*world, "core:swordsman", 0, a);
        require(world->possess(actor) && world->move_to(actor, b), "a real body can route to the opposite bank");
        unsigned ticks_on_bridge = 0;
        for (int tick = 0; tick < 350 && h.dist(world->inspect(actor)->position, b) > .3; ++tick) {
            world->step();
            const auto *body = world->inspect(actor);
            require(body && !body->airborne && terrain.legal(body->position), "crossing stays on native support");
            ticks_on_bridge += terrain.sample(body->position).bridge;
        }
        require(h.dist(world->inspect(actor)->position, b) < .3 && ticks_on_bridge > 10,
                "body crosses the actual outer deck instead of snapping to the other side");
        return;
    }
    throw std::runtime_error("No usable outer crossing fixture");
}
void hall(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const auto found = std::find_if(world->objects().begin(), world->objects().end(),
                                    [](const auto &o) { return o.base == "core:frontier_hall"; });
    require(found != world->objects().end() && found->walk_surfaces.size() >= 4,
            "authored hall has a lower floor, balcony and two stair supports");
    auto local = [&](double x, double y, double z) { return h.offset(found->position, x, y, z, found->yaw); };
    const auto front = terrain.surface(local(0, 0, 14));
    const auto body = stand(*world, "core:swordsman", 0, front);
    require(world->possess(body), "waystation route uses the native player body");
    for (const auto point : {local(0, .12, 0), local(0, 3.15, -5.8), terrain.surface(local(0, 0, -14))}) {
        require(world->move_to(body, point), "waystation has a native route to the next storey or exit");
        for (int tick = 0; tick < 900 && h.dist(world->inspect(body)->position, point) > .32; ++tick) {
            world->step();
            require(world->inspect(body) && !world->inspect(body)->airborne,
                    "hall route follows solid floors and stairs on foot");
        }
        if (const auto *a = world->inspect(body); h.dist(a->position, point) >= .32) {
            const auto frame = h.frame(found->position, found->yaw);
            auto describe = [&](h3::Vec p) {
                const auto v = h.log(found->position, p);
                std::cerr << '(' << h3::dot(v, frame.east) << ',' << h3::dot(v, frame.up) << ','
                          << h3::dot(v, frame.north) << ')';
            };
            std::cerr << "Hall stalled at ";
            describe(a->position);
            std::cerr << " headed to ";
            describe(point);
            std::cerr << " waypoint " << a->waypoint << '/' << a->route.size() << " moving=" << a->moving << '\n';
        }
        require(h.dist(world->inspect(body)->position, point) < .32,
                "actual walking reaches the furnished hall, balcony and second exit");
    }
}
void exploration(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain);
    // This fixture measures the native squad planner's patrol counters.
    // The default Lua pilots issue their own orders and skip that planner.
    world->set_actor_control_source({});
    world->reinforce_rate = 0;
    world->combat = false;
    require(world->set_preset("core:peace"), "peaceful scout fixture uses real diplomacy");
    for (int tick = 0; tick < 1050; ++tick)
        world->step();
    const auto &stats = world->stats();
    std::set<int> patrolling;
    for (const auto &s : world->squads())
        if (s.patrol_visits > 0)
            patrolling.insert(s.faction);
    std::cout << "patrol orders=" << stats.scouting_orders << " arrivals=" << stats.scouting_arrivals
              << " frontier=" << stats.frontier_arrivals << " yielded routes=" << stats.route_yields
              << " completed routes=" << stats.route_completions << '\n';
    require(patrolling.size() >= 3 && stats.scouting_arrivals >= 6 && stats.frontier_arrivals >= 2,
            "multiple companies physically scout different destinations beyond the old battlefield");
    require(stats.route_yields > 0 && stats.route_completions > 0 && stats.peak_route_queue > 0,
            "native route work defers and finishes under a populated real search load");
    require(stats.peak_route_edges <= limits::route_edges_per_tick &&
                stats.peak_route_sweep_work <= limits::route_sweep_work_per_tick,
            "route processing respects the same per-tick work bounds under load");
}
void sprint(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto body = stand(*world, "core:swordsman", 0, terrain.surface(h3::origin()));
    require(world->possess(body) && world->set_actor_value(body, Value::MaxStamina, 20) &&
                world->set_actor_value(body, Value::StaminaCurrent, 18) &&
                world->set_actor_value(body, Value::SprintMultiplier, 1.75),
            "sprint fixture edits actual native movement and pool values");
    const auto *actor = world->inspect(body);
    PlayerIntent intent;
    intent.north = 1;
    intent.facing = true;
    intent.facing_yaw = 0;
    intent.sprint = true;
    // Turn the initial pose before testing sprint; backing up cannot sprint.
    world->player_intent(PlayerIntent{0, 0, false, false, {}, 0, true});
    for (int tick = 0; tick < 30; ++tick)
        world->step();
    require(world->set_actor_value(body, Value::StaminaCurrent, 18), "set stamina after the stationary turn");
    world->player_intent(intent);
    for (int tick = 0; tick < 9; ++tick)
        world->step();
    require(actor->sprinting && actor->values.velocity > actor->values.effective(Value::MoveSpeed) * 1.6,
            "held sprint increases actual native distance per second");
    const double drain = actor->values.effective(Value::SprintDrain);
    near(actor->values.stamina(), 18 - 9 * drain * limits::step, .02,
         "admitted sprint movement pays native stamina");
    for (int tick = 9; tick < static_cast<int>(std::ceil(18 / (drain * limits::step))) + 2; ++tick)
        world->step();
    require(!actor->sprinting && actor->values.stamina() < 1 &&
                actor->values.velocity <= actor->values.effective(Value::MoveSpeed) + .01,
            "empty stamina falls back to walking with the button still held");
    world->player_intent({});
    for (int tick = 0; tick < 60; ++tick)
        world->step();
    require(actor->values.stamina() > 10, "stamina recovers after the native recovery delay");
    require(world->set_actor_value(body, Value::Morale, .24) && actor->values.effective(Value::Morale) == .24 &&
                !world->set_actor_value(body, Value::CurrentVelocity, 12),
            "current morale accepts a native write while measured velocity stays derived");
}
void attack_types(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const auto p = terrain.surface(h3::origin());
    const auto source = stand(*world, "core:swordsman", 0, p);
    const auto target = stand(*world, "core:archer", 1, terrain.surface(h.offset(p, 0, 0, 2.2)));
    require(world->set_armor(target, ArmorType::Heavy), "armor fixture uses plate independently of shields");
    for (int tick = 0; tick < 20; ++tick)
        world->step();
    world->combat = true;
    require(world->set_actor_value(source, Value::RangeMultiplier, .5) && !world->use_primary(source, target),
            "writable native range changes actual hit eligibility");
    require(world->set_actor_value(source, Value::RangeMultiplier, 1), "restore authored attack range");
    auto heard = [&](std::string_view id) {
        return std::any_of(world->events().begin(), world->events().end(), [&](const auto &e) { return e.sound == id; });
    };
    const auto hp = world->inspect(target)->values.health();
    require(world->use_primary(source, target), "start first sword stroke");
    bool swing = false, plate = false;
    for (int tick = 0; tick < 13; ++tick) {
        world->step();
        swing |= heard("core:steel");
        plate |= heard("core:hit_plate");
    }
    require(swing && plate,
            "sword swing and plate contact publish different procedural sound cues");
    near(world->inspect(target)->values.health(), hp - 18 * .85, 1e-8, "plate resists shipped blade damage");
    for (int tick = 0; tick < 36; ++tick)
        world->step();
    require(world->set_armor(target, ArmorType::Light) &&
                world->set_actor_value(target, Value::DamageTakenMultiplier, .5),
            "live target armor and damage resistance accept native writes");
    const auto before = world->inspect(target)->values.health();
    require(world->use_primary(source, target), "start second sword stroke");
    bool leather = false;
    plate = false;
    for (int tick = 0; tick < 13; ++tick) {
        world->step();
        leather |= heard("core:hit_leather");
        plate |= heard("core:hit_plate");
    }
    require(leather && !plate,
            "same sword distinguishes the new armor at impact");
    near(world->inspect(target)->values.health(), before - 9, 1e-8, "blade damage consumes new armor and resistance");
}
void straight_magic(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const auto caster = stand(*world, "core:arcanist", 0, terrain.surface(h3::origin()));
    require(world->possess(caster), "straight spell fixture uses a native aimed character");
    for (int tick = 0; tick < 20; ++tick)
        world->step();
    world->combat = true;
    PlayerIntent aim;
    aim.facing = aim.ability = true;
    aim.facing_yaw = .3;
    aim.facing_pitch = .25;
    world->player_intent(aim);
    world->step();
    const auto &spell = catalog.attacks.at(catalog.units.at("core:arcanist").attack);
    const auto charge_ticks = static_cast<unsigned>(std::ceil(spell.minimum_charge / limits::step));
    for (unsigned tick = 0; tick < charge_ticks; ++tick)
        world->step();
    require(world->projectiles().empty(), "the prepared spell waits for release");
    aim.ability = false;
    world->player_intent(aim);
    world->step();
    require(world->projectiles().size() == 1 && world->projectiles()[0].trajectory == Trajectory::Geodesic,
            "aimed spell uses the native geodesic trajectory");
    const auto first = world->projectiles()[0];
    world->player_intent({});
    const auto reference = h.log(first.launch, first.position);
    for (int tick = 0; tick < 10; ++tick) {
        world->step();
        require(world->projectiles().size() == 1, "clear geodesic cast remains in flight");
        const auto &bolt = world->projectiles()[0];
        near(h.dist(first.launch, bolt.position), bolt.age * 38, 2e-7, "spell travels at constant native speed");
        const auto tangent = h.log(first.launch, bolt.position);
        near(h3::dot(h3::unit(reference), h3::unit(tangent)), 1, 1e-10,
             "spell keeps the initial native aim without gravity or homing");
    }
}
void purposeful_sorties(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    world->set_actor_control_source({});
    const auto &space = terrain.space();
    world->reinforce_rate = 3;
    world->ai = true;
    for (int tick = 0; tick < 232; ++tick)
        world->step();
    require(world->stats().sorties >= default_faction_count, "recruits leave bases as companies");
    unsigned traveling = 0;
    for (const auto &company : world->squads())
        if (company.members.size() >= 3 && !company.rally_until &&
            space.dist(company.center, company.rally_point) > 6 &&
            (company.raid_keep >= 0 || company.patrol_site >= 0 || company.outpost >= 0))
            ++traveling;
    require(traveling >= 2, "multiple assembled companies physically travel with a shared objective");
}
void costly_pursuit(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    world->set_actor_control_source({});
    const auto &space = terrain.space();
    std::optional<std::pair<h3::Vec, h3::Vec>> lane;
    for (double v : {74., 73., 75., -74., -73., -75.}) {
        for (double u : {5.5, 6.5, 7.5}) {
            const auto west = terrain.surface(space.from_fermi(-u, v));
            const auto east = terrain.surface(space.from_fermi(u, v));
            if (!world->position_clear(west, .58) || !world->position_clear(east, .58) ||
                !world->visible_at(space.offset(west, 0, 1.55, 0), space.offset(east, 0, 1.23, 0)))
                continue;
            const auto path = terrain.path(terrain.nearest(west), terrain.nearest(east));
            if (!path.empty() && terrain.route_length(path) > 1.62 * space.dist(west, east) + 12) {
                lane = {{west, east}};
                break;
            }
        }
        if (lane)
            break;
    }
    require(lane.has_value(), "two visible banks are nearby but require a long native bridge route");
    const auto swordsman = stand(*world, "core:swordsman", 0, lane->first);
    const auto enemy = stand(*world, "core:swordsman", 1, lane->second);
    require(world->set_ai(enemy, false) && world->set_relation(0, 1, -1), "pursuit fixture uses an actual hostile");
    world->ai = world->combat = true;
    for (int tick = 0; tick < 140 && !world->stats().abandoned_pursuits; ++tick)
        world->step();
    require(world->stats().abandoned_pursuits > 0 && world->inspect(swordsman)->target != enemy,
            "visible enemy with a long route is dropped in favor of company orders");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        Terrain open(catalog.maps[0], 8147), rivers(catalog.maps[1], 8147);
        verify_map(open);
        verify_map(rivers);
        for (double curvature : {30., 100.})
            verify_map(Terrain(catalog.maps[1], 8147, curvature));
        outer_bridge(catalog, rivers);
        hall(catalog, open);
        sprint(catalog, open);
        attack_types(catalog, open);
        straight_magic(catalog, open);
        exploration(catalog, rivers);
        purposeful_sorties(catalog, open);
        costly_pursuit(catalog, rivers);
        std::cout << "PASS frontier gameplay\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL frontier: " << error.what() << '\n';
        return 1;
    }
}
