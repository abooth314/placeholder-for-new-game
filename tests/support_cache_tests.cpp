#include "sim/world.hpp"
#include <atomic>
#include <cmath>
#include <cstdlib>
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
bool same(h3::Vec a, h3::Vec b) {
    return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z;
}
bool current_proof(const Actor &actor) {
    return actor.support_known && same(actor.position, actor.support_position);
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    return world;
}
Handle stand(World &world, h3::Vec point, const char *base = "core:swordsman") {
    const auto body = world.spawn(base, 0, point);
    require(body && world.teleport(body, point) && world.possess(body),
            "support proof fixture uses validated native spawn, teleport and possession");
    const auto *actor = world.inspect(body);
    require(current_proof(*actor) && actor->support_verdict,
            "native placement immediately records its exact positive support proof");
    return body;
}
void oracle(const World &world, Handle body) {
    const auto *actor = world.inspect(body);
    require(actor != nullptr, "support proof fixture retains native live identity");
    if (current_proof(*actor))
        require(actor->support_verdict ==
                    world.supported(actor->position, world.catalog().units.at(actor->base).radius),
                "current actor proof agrees with the complete native supported predicate");
}
void idle(World &world, Handle body, int ticks) {
    const auto position = world.inspect(body)->position;
    const auto validations = world.stats().cpu.support_validation.calls;
    for (int tick = 0; tick < ticks; ++tick)
        world.step();
    const auto *actor = world.inspect(body);
    require(actor && !actor->airborne && same(actor->position, position) && current_proof(*actor) &&
                actor->support_verdict,
            "stationary native actor remains on its exact supported point");
    require(world.stats().cpu.support_validation.calls == validations,
            "unchanged actor position and geometry reuse proof without full support queries");
}
void stationary_and_teleport(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto body = stand(*world, terrain.surface(h3::origin()));
    idle(*world, body, 60);
    const auto &castle = world->fortresses()[0].body;
    const auto hall = space.offset(castle.position, 0, 3.6 * castle.scale, -3.7 * castle.scale, castle.yaw);
    require(world->teleport(body, hall), "native teleport changes support from terrain to upper hall");
    require(current_proof(*world->inspect(body)) && world->inspect(body)->support_verdict &&
                same(world->inspect(body)->support_position, hall),
            "teleport replaces the previous terrain proof with its exact validated floor point");
    oracle(*world, body);
    idle(*world, body, 45);
    const auto old_position = world->inspect(body)->position;
    const auto neighbour = world->spawn("core:swordsman", 0, space.offset(hall, 2, 0, 0));
    require(neighbour && !world->teleport(body, world->inspect(neighbour)->position),
            "support proof does not bypass dynamic body clearance at occupied destination");
    require(same(world->inspect(body)->position, old_position) && current_proof(*world->inspect(body)),
            "failed native teleport preserves the prior correct support proof");
    oracle(*world, body);
}
void structure_lifecycle(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0];
    const auto body = stand(*world, space.offset(castle.position, -8.1 * castle.body.scale, 5.6 * castle.body.scale,
                                                 1.5 * castle.body.scale, castle.yaw));
    const double initial_height = space.height(world->inspect(body)->position);
    const auto original_revision = world->inspect(body)->support_revision;
    idle(*world, body, 20);
    require(world->kill(castle.handle) && !world->inspect(body)->support_known,
            "ruining a fortress immediately invalidates actor support proof");
    const auto validations = world->stats().cpu.support_validation.calls;
    world->step();
    require(world->inspect(body) && world->inspect(body)->airborne &&
                space.height(world->inspect(body)->position) < initial_height &&
                world->stats().cpu.support_validation.calls > validations,
            "geometry revision forces full revalidation and actual gravity when the floor disappears");
    for (int tick = 0; tick < 100 && world->inspect(body) && world->inspect(body)->airborne; ++tick) {
        world->step();
        oracle(*world, body);
    }
    require(world->inspect(body) && !world->inspect(body)->airborne &&
                world->inspect(body)->support_revision != original_revision,
            "falling actor lands on a newly verified support instead of hovering on the removed floor");
    oracle(*world, body);
    idle(*world, body, 20);
    require(world->teleport(body, terrain.surface(h3::origin())),
            "actor clears the native fortress rebuild footprint");
    const auto ruined_revision = world->inspect(body)->support_revision;
    for (int tick = 0; tick < 1000 && castle.ruined; ++tick)
        world->step();
    require(!castle.ruined && world->stats().rebuilds == 1 &&
                world->inspect(body)->support_revision != ruined_revision &&
                current_proof(*world->inspect(body)),
            "rebuilt native geometry advances revision and refreshes stationary actor support");
    require(world->teleport(body, space.offset(castle.position, 0, 3.6 * castle.body.scale,
                                               -3.7 * castle.body.scale, castle.yaw)),
            "rebuilt upper floor again admits validated native placement");
    oracle(*world, body);
    idle(*world, body, 30);
}
void jumping(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto body = stand(*world, terrain.surface(h3::origin()));
    require(world->jump(body) && !world->inspect(body)->support_known,
            "jump invalidates a grounded proof before airborne motion");
    int ticks = 0;
    do {
        world->step();
        oracle(*world, body);
        require(space.height(world->inspect(body)->position) >=
                    terrain.height(world->inspect(body)->position) - 1e-5,
                "airborne proof changes cannot put feet inside native solid terrain");
    } while (++ticks < 70 && world->inspect(body)->airborne);
    require(ticks > 20 && ticks < 35 && current_proof(*world->inspect(body)) &&
                world->inspect(body)->support_verdict,
            "actual landing restores a positive support proof at canonical native flight time");
    idle(*world, body, 30);
}
void partial_riser(const Catalog &catalog) {
    auto recipe = catalog.maps[0];
    // The legacy foundation supplies a riser larger than one physical tick.
    recipe.keep_scale = 1;
    Terrain terrain(recipe, 8147, 30);
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0];
    const auto start = terrain.surface(space.offset(castle.position, 0, 0, 10.5 * castle.body.scale, castle.yaw));
    const auto goal = space.offset(castle.position, 0, 0, 6 * castle.body.scale, castle.yaw);
    const auto body = stand(*world, start, "core:cleric");
    require(world->move_to(body, goal), "shared native command admits the small curved foundation riser");
    bool partial_seen = false;
    for (int tick = 0; tick < 240 && space.dist(world->inspect(body)->position, goal) > .18; ++tick) {
        const auto position = world->inspect(body)->position;
        const double budget = world->inspect(body)->values.effective(Value::MoveSpeed) * limits::step;
        world->step();
        const auto *actor = world->inspect(body);
        require(actor && space.dist(position, actor->position) <= budget + .001,
                "support proofs never promote a partial stair transition beyond native movement budget");
        const bool full = world->supported(actor->position, catalog.units.at(actor->base).radius);
        if (current_proof(*actor))
            require(
                actor->support_verdict == full,
                "partial riser metadata cannot claim a positive or negative proof without native agreement");
        if (actor->step_target && !full) {
            partial_seen = true;
            require(!actor->support_known || !actor->support_verdict,
                    "unsupported intermediate riser point cannot reuse its previous floor proof");
        }
    }
    require(partial_seen && space.dist(world->inspect(body)->position, goal) < .18 &&
                !world->inspect(body)->airborne && current_proof(*world->inspect(body)),
            "partial native riser completes onto real support without a false-proof hover or floor jump");
    oracle(*world, body);
    world->player_intent({});
    for (int tick = 0; tick < 10 && world->inspect(body)->moving; ++tick)
        world->step();
    idle(*world, body, 20);
}
void repeated_terrain_moves(const Catalog &catalog) {
    auto recipe = catalog.maps[0];
    auto samples = std::make_shared<std::atomic<std::uint64_t>>(0);
    recipe.rivers = 0;
    recipe.generate_scenery = false;
    recipe.buildings.clear();
    recipe.keep_cellar.reset();
    recipe.layout = TerrainLayout{};
    recipe.layout->height = [samples](double east, double north) {
        ++*samples;
        return 4. + .01 * east + .004 * std::sin(north);
    };
    recipe.layout->trail = [](double, double) { return 0.; };
    Terrain terrain(recipe, 8147);
    const auto &space = terrain.space();
    auto fresh = quiet(catalog, terrain), cached = quiet(catalog, terrain);
    // This fixture supplies player input and stationary native blockers. The
    // stock external Lua source owns SquadAI independently of World::ai.
    fresh->set_actor_control_source({});
    cached->set_actor_control_source({});
    const auto populate = [&](World &world) {
        const auto center = terrain.surface(h3::origin());
        const auto body = stand(world, center);
        const double radius = catalog.units.at("core:swordsman").radius;
        // A live-body queue blocks every candidate direction. Terrain remains
        // valid, and a later removal must let the cached terrain path through.
        std::vector<Handle> blockers;
        for (int i = 0; i < 6; ++i) {
            const double angle = i * 1.0471975511965976;
            const auto point = terrain.surface(space.offset(center, (2 * radius + .035) * std::cos(angle), 0.,
                                                                      (2 * radius + .035) * std::sin(angle)));
            const auto blocker = world.spawn("core:swordsman", 0, point);
            require(bool(blocker), "terrain memo fixture creates actual live body contacts");
            blockers.push_back(blocker);
        }
        return std::pair{body, blockers};
    };
    const auto [fresh_body, fresh_blockers] = populate(*fresh);
    const auto [cached_body, cached_blockers] = populate(*cached);
    require(fresh->digest() == cached->digest(), "terrain memo fixtures begin with identical native state");
    const auto start = cached->inspect(cached_body)->position;
    auto other = quiet(catalog, terrain);
    other->set_actor_control_source({});
    stand(*other, terrain.surface(h3::origin()));
    other->player_intent({.east = -1.});
    std::uint64_t fresh_samples = 0, cached_samples = 0;
    const auto prepare = [&](World &world, const std::vector<Handle> &blockers, int tick) {
        const PlayerIntent intent{.east = tick < 35 ? 1. : .5, .north = tick < 35 ? 0. : .75};
        world.player_intent(intent);
        if (tick == 70) {
            for (unsigned i = 0; i < blockers.size(); ++i) {
                const auto point = terrain.surface(space.from_fermi(12. + i * 2., 12.));
                require(world.teleport(blockers[i], point), "queue clears through native relocation");
            }
        }
    };
    std::vector<std::pair<std::uint64_t, h3::Vec>> reference;
    for (int tick = 0; tick < 100; ++tick) {
        // Interleaving another live world expires the thread's memo before
        // every reference step. The cached replay then runs uninterrupted.
        other->step();
        prepare(*fresh, fresh_blockers, tick);
        const auto before = samples->load();
        fresh->step();
        fresh_samples += samples->load() - before;
        reference.emplace_back(fresh->digest(), fresh->inspect(fresh_body)->position);
    }
    for (int tick = 0; tick < 100; ++tick) {
        prepare(*cached, cached_blockers, tick);
        const auto before = samples->load();
        cached->step();
        cached_samples += samples->load() - before;
        if (!same(reference[tick].second, cached->inspect(cached_body)->position))
            throw std::runtime_error("Terrain memo position mismatch at tick " + std::to_string(tick));
        ++assertions;
        if (reference[tick].first != cached->digest())
            throw std::runtime_error("Terrain memo replay mismatch at tick " + std::to_string(tick) +
                                     ": " + std::to_string(reference[tick].first) + " / " +
                                     std::to_string(cached->digest()));
        ++assertions;
    }
    require(space.dist(start, cached->inspect(cached_body)->position) > .5,
            "removing live blockers admits actual motion through a previously blocked cached path");
    require(std::getenv("CURVED_DISABLE_TERRAIN_MOVE_CACHE") ? cached_samples == fresh_samples :
                                                            cached_samples < fresh_samples,
            "terrain memo reuses repeated work and the diagnostic opt-out retains the complete calculation");
    std::cout << "Terrain movement recipe samples: fresh=" << fresh_samples << " cached=" << cached_samples << '\n';
    auto sight_world = quiet(catalog, terrain);
    const auto buried_from = space.from_fermi(-2., 0., 3.7), buried_to = space.from_fermi(2., 0., 3.7);
    require(!sight_world->visible_at(buried_from, buried_to), "buried native terrain ray is blocked");
    const auto before_sight = samples->load();
    for (int i = 0; i < 20; ++i)
        require(!sight_world->visible_at(buried_from, buried_to), "repeated terrain sight keeps its blocked verdict");
    require(std::getenv("CURVED_DISABLE_TERRAIN_SIGHT_CACHE") ? samples->load() > before_sight :
                                                             samples->load() == before_sight,
            "exact terrain sight reuses its calculation and the opt-out restores full queries");
    for (int i = -20; i <= 20; ++i)
        for (double height : {3.7, 4.01, 4.5, 6.}) {
            const auto from = space.from_fermi(-2., i * .1, height);
            const auto to = space.from_fermi(2., -i * .1, height);
            require(sight_world->visible_at(from, to) == terrain.line_of_sight(from, to),
                    "terrain sight reuse agrees with the complete native ray for changed endpoints");
        }
    const auto clear_from = space.from_fermi(-2., 0., 6.), clear_to = space.from_fermi(2., 0., 6.);
    require(sight_world->visible_at(clear_from, clear_to), "original terrain has a clear native ray");
    recipe.layout->height = [](double, double) { return 8.; };
    Terrain replacement(recipe, 8147);
    const auto replaced_world = quiet(catalog, replacement);
    require(!replaced_world->visible_at(clear_from, clear_to), "replacement world cannot reuse another terrain's ray");
    require(sight_world->visible_at(clear_from, clear_to), "returning to the original world restores its terrain ray");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        Terrain terrain(catalog.maps[0], 8147);
        stationary_and_teleport(catalog, terrain);
        structure_lifecycle(catalog, terrain);
        jumping(catalog, terrain);
        partial_riser(catalog);
        repeated_terrain_moves(catalog);
        std::cout << "PASS support cache (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL support cache: " << e.what() << '\n';
        return 1;
    }
}
