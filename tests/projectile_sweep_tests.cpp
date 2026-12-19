#include "weapon_fixture.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->reinforce_rate = 0;
    return world;
}
Handle body(World &world, const char *base, int faction, h3::Vec point) {
    const auto handle = world.spawn(base, faction, point);
    require(handle && world.teleport(handle, point),
            "sweep fixture admits actual native body at exact supported point");
    return handle;
}
struct Contact {
    Handle body;
    h3::Vec point, previous;
    unsigned ticks;
    std::uint64_t body_tests;
};
// Independent uncached reference of the documented trajectory and actor shape.
// It scans all native bodies, reconstructing frames at every physical sample;
// it does not use the spatial broad phase or the optimized sweep preparation.
Contact reference(const World &world, const Projectile &flight) {
    const auto &space = world.terrain().space();
    const bool straight = flight.trajectory == Trajectory::Geodesic;
    const auto lifetime = flight.duration * (flight.siege || straight || flight.ballistic() ? 1 : 1.6);
    auto point_at = [&](double fraction) {
        if (straight)
            return space.exp(flight.launch, flight.flight * fraction);
        return space.lift(space.exp(flight.from_base, flight.flight * fraction),
                          std::lerp(flight.from_height, flight.to_height, fraction) +
                              4 * flight.arc * fraction * (1 - fraction));
    };
    auto position = flight.position;
    double age = flight.age;
    const auto actors = world.actors();
    std::uint64_t tests = 0;
    for (unsigned tick = 1; tick <= 200; ++tick) {
        const auto previous = position;
        const double begin = age / flight.duration;
        age = std::min(lifetime, age + limits::step);
        const double end = age / flight.duration;
        const auto destination = point_at(end);
        const int samples = std::max(1, static_cast<int>(std::ceil(space.dist(position, destination) / .08)));
        for (int sample = 1; sample <= samples; ++sample) {
            const double fraction = std::lerp(begin, end, static_cast<double>(sample) / samples);
            position = point_at(fraction);
            if ((flight.ballistic() || fraction > .01) &&
                space.height(position) < world.terrain().height(position) + flight.radius)
                return {{}, position, previous, tick, tests};
            for (auto handle : actors)
                if (const auto *actor = world.inspect(handle); actor && handle.ref != flight.source) {
                    ++tests;
                    const auto &definition = world.catalog().units.at(actor->base);
                    const auto frame = space.frame(actor->position);
                    const auto delta = space.log(actor->position, position);
                    const double x = space.dot(delta, frame.east), z = space.dot(delta, frame.north),
                                 y = space.dot(delta, frame.up);
                    const double dy = y - std::clamp(y, .35, definition.has(Capability::Siege) ? 1.65 : 1.45);
                    const double radius = definition.radius * .72 + flight.radius;
                    if (x * x + z * z + dy * dy < radius * radius)
                        return {handle, position, previous, tick, tests};
                }
        }
        if (age >= lifetime)
            break;
    }
    throw std::runtime_error("Reference trajectory did not meet the fixture's target or terrain");
}
void actual_outcome(const Catalog &catalog, const Terrain &terrain, const char *base) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto center = terrain.surface(h3::origin());
    const auto source = body(*world, base, 0, center);
    const double distance = catalog.units.at(base).has(Capability::Siege) ? 15. : 8.;
    const auto target = body(*world, "core:swordsman", 1, terrain.surface(space.offset(center, 0, 0, distance)));
    require(world->possess(source) && world->set_relation(0, 1, -1),
            "sweep fixture uses real possession and outgoing enemy eligibility");
    for (double z : {2.0, 4.0, 6.0, 8.0, 10.0})
        for (double x : {-2.6, 2.6})
            body(*world, "core:swordsman", 0, terrain.surface(space.offset(center, x, 0, z)));
    for (int tick = 0; tick < 20; ++tick)
        world->step();
    const double health = world->inspect(target)->values.health();
    const double mana = world->inspect(source)->values.mana();
    require(test::launch(*world, source, target) && world->projectiles().size() == 1,
            "actual native arrow, stone or magic attack creates one flight");
    const auto flight = world->projectiles().front();
    const auto &attack = catalog.attacks.at(catalog.units.at(base).attack);
    near(world->inspect(source)->values.mana(), mana - attack.mana_cost, 1e-10,
         "admitted native projectile preserves exactly one authored mana debit");
    require(!world->use_primary(source, target), "projectile preparation does not bypass native cooldown");
    const auto expected = reference(*world, flight);
    require(expected.body == target && expected.body_tests > 30,
            "uncached full-scene reference reaches the real forward body amid near-lane decoys");
    const auto before_narrow = world->queries().projectile_actor_narrow;
    const auto before_structures = world->queries().projectile_structure_narrow;
    const auto started = std::chrono::steady_clock::now();
    unsigned ticks = 0;
    while (!world->projectiles().empty() && !world->projectiles().front().stone && ticks++ < 200)
        world->step();
    const double elapsed =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
    require(ticks == expected.ticks &&
                (flight.siege ? world->projectiles().size() == 1 && world->projectiles().front().stone.has_value()
                              : world->projectiles().empty() && world->remnants().size() == 1),
            "native optimized flight preserves independent contact tick and publishes its physical impact state");
    // This fixture fires at a heavy swordsman. Check the shipped matchup
    // independently of the combat owner's lookup table.
    double damage = flight.damage * (attack.magical ? 1.30 : flight.siege ? 1.15 : .75);
    if (flight.splash > .1 && !flight.siege) {
        const auto target_center = space.offset(world->inspect(target)->position, 0, .9, 0);
        const double distance = space.dist(target_center, expected.point);
        require(distance < flight.splash && terrain.line_of_sight(expected.point, target_center),
                "stone contact retains native visible splash admission");
        damage *= .4 + .6 * (1 - distance / flight.splash);
    }
    require(world->inspect(target) != nullptr,
            "known forward contact leaves fixture body alive for health comparison");
    near(world->inspect(target)->values.health(), health - damage, 2e-8,
         "optimized native collision preserves uncached direct or splash health outcome");
    auto point = expected.point;
    if (flight.siege) {
        const auto event = std::find_if(world->events().begin(), world->events().end(),
                                        [](const auto &e) { return e.kind == Feedback::Stone; });
        require(event != world->events().end(), "siege impact publishes the original contact before rebound");
        point = event->position;
    } else
        point = world->remnants().front().position;
    near(space.dist(point, expected.point), 0, 2e-8,
         "actual impact anchors its feedback at the independent physical contact");
    require(world->stats().shots == 1 && world->stats().hits == 1 &&
                !world->stats().projectile_arrows_missed && !world->stats().projectile_arrows_shielded &&
                !world->stats().projectile_magic_missed && !world->stats().projectile_magic_expired &&
                world->queries().projectile_actor_narrow > before_narrow &&
                world->queries().projectile_structure_narrow == before_structures,
            "frame reuse keeps real damage/collision consumers and excludes distant static geometry");
    for (auto handle : world->actors())
        if (handle != source && handle != target)
            near(world->inspect(handle)->values.health(),
                 world->inspect(handle)->values.effective(Value::MaxHealth), 1e-10,
                 "near-lane allied bodies keep native outgoing splash protection");
    std::cout << "L=" << space.radius() << ' ' << base << " flight_ticks=" << ticks
              << " native_actor_tests=" << world->queries().projectile_actor_narrow - before_narrow
              << " uncached_all_body_tests=" << expected.body_tests << " native_flight_us=" << elapsed
              << '\n';
}
void lethal_order(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto center = terrain.surface(h3::origin());
    const auto first = body(*world, "core:archer", 0, terrain.surface(space.offset(center, -.9, 0, 0)));
    const auto second = body(*world, "core:archer", 0, terrain.surface(space.offset(center, .9, 0, 0)));
    const auto target = body(*world, "core:swordsman", 1, terrain.surface(space.offset(center, 0, 0, 1.8)));
    require(world->possess(first) && world->set_relation(0, 1, -1) &&
                world->set_actor_value(target, Value::HealthCurrent, 5),
            "lethal sweep fixture uses one low-health live target and two independent native shooters");
    for (int tick = 0; tick < 20; ++tick)
        world->step();
    require(world->use_primary(first, target) && world->use_primary(second, target) &&
                test::wait_for_shots(*world, 2) && world->projectiles().size() == 2,
            "two actual native projectiles are admitted before their shared contact tick");
    for (int tick = 0; tick < 20 && !world->projectiles().empty(); ++tick)
        world->step();
    const auto lodged = std::count_if(world->remnants().begin(), world->remnants().end(), [&](const auto &remnant) {
        return remnant.attachment && remnant.attachment->owner == target;
    });
    require(
        !world->inspect(target) && world->stats().hits == 1 && lodged == 1 &&
            world->factions()[0].kills == 1 && world->factions()[1].losses == 1,
        "later sweep filters a same-tick dead handle instead of colliding with stale prepared body geometry");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        auto catalog = load_catalog(root / "assets", root / "user");
        // Shield contact has its own fixture; this differential models body contact alone.
        catalog.units.at("core:swordsman").capabilities &= ~static_cast<unsigned>(Capability::Shield);
        // Isolate the unchanged terrain/body sweep owner from unrelated buildings
        // in small-curvature fixtures; wall cover has its own native regressions.
        for (auto &[id, visual] : catalog.visuals) {
            (void)id;
            visual.surfaces.clear();
            for (auto &part : visual.parts)
                part.solid = part.walkable = false;
        }
        for (double L : {8.0, 48.0, 160.0}) {
            auto recipe = catalog.maps[0];
            recipe.radius = std::min(70.0, L * 2.7);
            recipe.area_scale = 1;
            recipe.keep_scale = 1;
            recipe.keep_ring_fraction = 0;
            recipe.relief = 0;
            recipe.rivers = 0;
            recipe.keep_cellar.reset();
            recipe.buildings.clear();
            Terrain terrain(recipe, 8147, L, 17);
            for (const char *base : {"core:archer", "core:catapult", "core:arcanist"})
                actual_outcome(catalog, terrain, base);
            if (L == 48)
                lethal_order(catalog, terrain);
        }
        auto sphere = catalog.maps[0];
        sphere.geometry = h3::Geometry::Spherical;
        sphere.curvature_radius = 96;
        sphere.radius = 60;
        sphere.area_scale = 1;
        sphere.keep_scale = 1;
        sphere.keep_ring_fraction = 0;
        sphere.rolling_hills = false;
        sphere.relief = 0;
        sphere.rivers = 0;
        sphere.keep_cellar.reset();
        sphere.buildings.clear();
        const Terrain spherical(sphere, 8147, 48, 29);
        for (const char *base : {"core:archer", "core:catapult", "core:arcanist"})
            actual_outcome(catalog, spherical, base);
        std::cout << "PASS projectile sweep (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL projectile sweep: " << e.what() << '\n';
        return 1;
    }
}
