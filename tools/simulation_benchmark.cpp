#include "bots/runtime.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {
using namespace curved;
using Json = nlohmann::json;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
Json distribution(std::vector<double> values) {
    if (values.empty()) return nullptr;
    const double mean = std::accumulate(values.begin(), values.end(), 0.) / values.size();
    std::ranges::sort(values);
    return {{"samples", values.size()}, {"mean", mean}, {"p50", values[(values.size() - 1) / 2]},
            {"p95", values[(values.size() - 1) * 95 / 100]}, {"p99", values[(values.size() - 1) * 99 / 100]}};
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc < 3 || argc > 6)
            throw std::runtime_error("Expected repository, managed output, [measured ticks=300], [warmup=900], [population=240]");
        const auto root = fs::absolute(argv[1]).lexically_normal(), output = fs::absolute(argv[2]).lexically_normal();
        if (!output.generic_string().starts_with((root / "out").generic_string() + '/'))
            throw std::runtime_error("Evidence must remain inside the repository out directory");
        const unsigned ticks = argc > 3 ? static_cast<unsigned>(std::stoul(argv[3])) : 300;
        const unsigned warmup = argc > 4 ? static_cast<unsigned>(std::stoul(argv[4])) : 900;
        const unsigned population = argc > 5 ? static_cast<unsigned>(std::stoul(argv[5])) : 240;
        if (!ticks || ticks > 3600 || warmup > 3600 || population < 40 || population > 384)
            throw std::runtime_error("Benchmark work is outside the bounded range");
        const auto catalog = load_catalog(root / "assets", {});
        Terrain terrain(catalog.maps.front(), 8147, 48);
        auto world = std::make_unique<World>(catalog, terrain, true, population);
        std::vector<std::string> units;
        for (const auto &[id, definition] : catalog.units)
            if (definition.spawn && definition.reinforce && definition.weight > 0) units.push_back(id);
        for (unsigned team = 0; team < world->faction_count(); ++team) {
            std::vector<std::string> allowed;
            for (const auto &id : units) if (world->spawn_class_allowed(team, id)) allowed.push_back(id);
            if (allowed.empty()) continue;
            for (unsigned i = world->factions()[team].alive; i < world->reinforcement_quota(team); ++i)
                if (!world->spawn_reinforcement(allowed[i % allowed.size()], team))
                    throw std::runtime_error("Could not fill the native population fixture");
        }
        world->replan();
        std::cout << "Warming " << warmup << " native ticks with " << world->actors().size() << " actors\n";
        for (unsigned i = 0; i < warmup; ++i) world->step();
        const auto initial = world->stats().cpu;
        const auto initial_digest = world->digest();
        std::vector<std::string> digests;
        std::vector<double> durations;
        durations.reserve(ticks);
        const auto start = Clock::now();
        for (unsigned i = 0; i < ticks; ++i) {
            world->step();
            durations.push_back(world->stats().last_tick_ms);
            if ((i + 1) % 30 == 0 || i + 1 == ticks) digests.push_back(std::to_string(world->digest()));
        }
        const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        const auto &cpu = world->stats().cpu;
        const auto calls = [](const NativeTiming &end, const NativeTiming &begin) { return end.calls - begin.calls; };
        Json result{{"schema", 1}, {"success", true}, {"scene", "populated-sandbox"}, {"seed", terrain.seed()},
            {"catalog_fingerprint", catalog.fingerprint}, {"population", population}, {"peak_actors", world->stats().peak_actors},
            {"warmup_ticks", warmup}, {"measured_ticks", ticks}, {"measured_seconds", ticks * limits::step},
            {"wall_seconds", elapsed}, {"ticks_per_second", ticks / elapsed}, {"tick_ms", distribution(durations)},
            {"initial_digest", std::to_string(initial_digest)}, {"digest_every_30_ticks", digests},
            {"final_digest", std::to_string(world->digest())}, {"path_failures", world->stats().path_failures},
            {"melee", world->stats().melee}, {"hits", world->stats().hits}, {"lua_errors", world->stats().lua_errors},
            {"computed_queries", {{"terrain_moves", calls(cpu.terrain_movement, initial.terrain_movement)},
                {"structure_moves", calls(cpu.structure_movement, initial.structure_movement)},
                {"support", calls(cpu.support_queries, initial.support_queries)},
                {"support_admission", calls(cpu.support_admission, initial.support_admission)},
                {"static_collision", calls(cpu.static_collision, initial.static_collision)},
                {"body_collision", calls(cpu.body_collision, initial.body_collision)},
                {"body_pairs", cpu.body_pairs - initial.body_pairs}}},
            {"surface_cache", std::getenv("CURVED_DISABLE_SURFACE_MOVE_CACHE") == nullptr},
            {"indoor_cache", std::getenv("CURVED_DISABLE_INDOOR_CACHE") == nullptr},
            {"structure_sight_cache", std::getenv("CURVED_DISABLE_STRUCTURE_SIGHT_CACHE") == nullptr},
            {"window_opened", false}, {"audio_device_opened", false}, {"learning_enabled", false}};
        fs::create_directories(output);
        std::ofstream(filesystem_io_path(output / "receipt.json")) << result.dump(2) << '\n';
        std::cout << result.dump(2) << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Simulation benchmark failed: " << error.what() << '\n';
        return 1;
    }
}
