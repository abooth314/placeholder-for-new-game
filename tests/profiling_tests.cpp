#include "weapon_fixture.hpp"
#include "guardian_fixture.hpp"
#include "app/frame_step_budget.hpp"
#include "sim/world.hpp"
#include <array>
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
constexpr std::array slices = {
    &NativeCpuProfile::planning, &NativeCpuProfile::routing, &NativeCpuProfile::graph_build,
    &NativeCpuProfile::bot_observe, &NativeCpuProfile::bot_invoke, &NativeCpuProfile::bot_push,
    &NativeCpuProfile::bot_validate, &NativeCpuProfile::terrain_route_advice,
    &NativeCpuProfile::bot_self, &NativeCpuProfile::bot_contacts, &NativeCpuProfile::bot_contact_sight,
    &NativeCpuProfile::bot_objects, &NativeCpuProfile::bot_projectiles,
    &NativeCpuProfile::connectors, &NativeCpuProfile::search, &NativeCpuProfile::static_segments,
    &NativeCpuProfile::static_collision, &NativeCpuProfile::body_collision, &NativeCpuProfile::support_queries,
    &NativeCpuProfile::support_admission, &NativeCpuProfile::support_validation, &NativeCpuProfile::movement,
    &NativeCpuProfile::terrain_movement, &NativeCpuProfile::structure_movement, &NativeCpuProfile::combat,
    &NativeCpuProfile::adaptive_combat, &NativeCpuProfile::combat_contacts, &NativeCpuProfile::combat_contact_sight,
    &NativeCpuProfile::combat_environment, &NativeCpuProfile::combat_learner, &NativeCpuProfile::combat_sight_prepare,
    &NativeCpuProfile::combat_sight_submit, &NativeCpuProfile::combat_sight_read};

std::array<double, slices.size()> times(const NativeCpuProfile &profile) {
    std::array<double, slices.size()> result{};
    for (std::size_t i = 0; i < slices.size(); ++i)
        result[i] = (profile.*slices[i]).microseconds;
    return result;
}
void counters(const World &a, const World &b) {
    const auto &first = a.stats().cpu, &second = b.stats().cpu;
    for (auto member : slices) {
        const auto &left = first.*member, &right = second.*member;
        require(left.calls == right.calls, "timing opt-in preserves each exact native call counter");
        require(left.enabled == first.enabled && right.enabled == second.enabled,
                "every native slice follows its owning world's timing mode");
        require(std::isfinite(left.microseconds) && left.microseconds >= 0 &&
                    std::isfinite(right.microseconds) && right.microseconds >= 0,
                "optional slice clocks retain finite nonnegative cumulative durations");
    }
    require(first.body_pairs == second.body_pairs && first.actor_support_hits == second.actor_support_hits &&
                first.actor_support_misses == second.actor_support_misses &&
                first.combat_sight_cache_hits == second.combat_sight_cache_hits &&
                first.terrain_nodes_reused == second.terrain_nodes_reused &&
                first.terrain_edges_reused == second.terrain_edges_reused,
            "observer work counters remain identical with slice clocks on or off");
    require(a.queries().structure_candidates == b.queries().structure_candidates &&
                a.queries().structure_narrow == b.queries().structure_narrow &&
                a.queries().projectile_actor_narrow == b.queries().projectile_actor_narrow &&
                a.queries().projectile_structure_narrow == b.queries().projectile_structure_narrow,
            "timing mode cannot alter conservative candidates or native narrow-phase work");
    require(a.digest() == b.digest(), "slice clock mode and world epoch cannot alter the native replay digest");
}

void populate(World &world) {
    // This fixture measures native planning slices. The stock scripted source
    // now owns ordinary SquadAI, so select the native test controller explicitly.
    world.set_actor_control_source({});
    world.reinforce_rate = 0;
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto center = terrain.surface(h3::origin());
    const auto archer = world.spawn("core:archer", 0, center);
    const auto enemy = world.spawn("core:swordsman", 1, terrain.surface(space.offset(center, 11, 0, 0)));
    const auto cleric = world.spawn("core:cleric", 0, terrain.surface(space.offset(center, -4, 0, 0)));
    const auto guard =
        world.spawn(test::guardian_base, 0, terrain.surface(space.offset(center, -2, 0, 4)));
    require(archer && enemy && cleric && guard, "timing parity uses actual native combat and Lua-capable bodies");
    require(world.damage_actor(archer, 35), "timing parity creates a real native healing need");
    require(world.possess(archer) && world.set_relation(0, 1, -1),
            "timing parity uses native possession and outgoing enemy eligibility");
    world.ai = world.combat = false;
    // Spawns have a genuine randomized recovery of up to .5 seconds. Let
    // native fixed steps expire it before requiring an admitted attack.
    for (int tick = 0; tick < 20; ++tick)
        world.step();
    require(world.inspect(archer)->cooldown == 0, "native spawn recovery expires before the parity attack");
    world.combat = true;
    require(test::launch(world, archer, enemy) && world.projectiles().size() == 1 && world.stats().shots == 1,
            "timing parity launches exactly one real native projectile after spawn recovery");
    world.release();
    world.ai = true;
    world.replan();
}

void parity(const Catalog &catalog, const Terrain &terrain) {
    auto untimed = std::make_unique<World>(catalog, terrain, false);
    auto timed = std::make_unique<World>(catalog, terrain, false);
    require(!untimed->stats().cpu.enabled && !timed->stats().cpu.enabled,
            "native slice clocks default off in ordinary gameplay");
    timed->enable_native_timing(true);
    populate(*untimed);
    populate(*timed);
    counters(*untimed, *timed);
    const auto prior_combat_calls = timed->stats().cpu.combat.calls;
    for (int tick = 0; tick < 90; ++tick) {
        untimed->step();
        timed->step();
        counters(*untimed, *timed);
        for (double duration : times(untimed->stats().cpu))
            require(duration == 0, "disabled clocks record calls without accumulating slice durations");
    }
    require(timed->stats().cpu.combat.calls == prior_combat_calls + 90 && timed->stats().cpu.planning.calls > 0 &&
                timed->stats().cpu.support_queries.calls > 0 && timed->stats().shots > 0,
            "parity run covers native planning, supports, projectile flight and every combat phase");
    require(timed->stats().cpu.combat.microseconds > 0 && timed->stats().cpu.movement.microseconds > 0 &&
                timed->stats().cpu.support_queries.microseconds > 0,
            "explicit profiling actually measures multiple nested native slices");
    require(untimed->stats().last_tick_ms > 0 && timed->stats().last_tick_ms > 0,
            "whole-tick timing remains available in both gameplay modes");

    timed->enable_native_timing(false);
    const auto stopped = times(timed->stats().cpu);
    for (int tick = 0; tick < 20; ++tick) {
        untimed->step();
        timed->step();
        counters(*untimed, *timed);
        require(times(timed->stats().cpu) == stopped,
                "disabling profiling freezes durations while simulation and call counters continue");
    }
    untimed->enable_native_timing(true);
    for (int tick = 0; tick < 10; ++tick) {
        untimed->step();
        timed->step();
        counters(*untimed, *timed);
    }
    require(untimed->stats().cpu.combat.microseconds > 0 && times(timed->stats().cpu) == stopped,
            "independent worlds can switch profiling mode without changing native outcomes");

    // Compare real native ticks split across overloaded render frames with the
    // same ticks run directly. The simulated clock makes the scheduling test
    // independent of this machine's load and never interrupts a native step.
    using namespace std::chrono_literals;
    unsigned pending = limits::max_catchup, frames = 0, steps = 0;
    const auto before = timed->stats().ticks;
    const auto origin = FrameStepBudget::Clock::time_point{};
    while (pending) {
        auto now = origin + frames * 100ms;
        const FrameStepBudget budget(now);
        unsigned in_frame = 0;
        while (pending && !budget.should_yield(in_frame, now)) {
            untimed->step();
            timed->step();
            require(untimed->digest() == timed->digest(), "yielding between native steps preserves outcomes");
            --pending;
            ++in_frame;
            ++steps;
            now += frames == 0 ? 3ms : 12ms;
        }
        require(in_frame == (frames == 0 ? 3U : 1U),
                "the frame budget permits cheap catch-up steps and yields after a slow step");
        ++frames;
        require(frames <= limits::max_catchup, "every queued step eventually makes progress");
    }
    require(steps == limits::max_catchup && timed->stats().ticks == before + steps,
            "render yields neither discard nor duplicate the admitted native ticks");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        auto catalog = load_catalog(root / "assets", root / "user");
        test::add_guardian(catalog);
        Terrain terrain(catalog.maps[0], 8147);
        parity(catalog, terrain);
        std::cout << "PASS profiling (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL profiling: " << error.what() << '\n';
        return 1;
    }
}
