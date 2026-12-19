#include "app/training_episode.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace curved;
namespace ai = curved::combat_ai;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) { ++assertions; if (!condition) throw std::runtime_error(message); }
// This test compute produces a stationary free policy at the actual learner
// boundary. It verifies episode ownership and native events, not trained skill.
class EpisodeCompute final : public ai::Compute {
  public:
    bool submit_inference(std::span<const ai::ModelBank>, std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &, const ai::Weights &, std::span<const ai::Sequence>) override { return false; }
    ai::Poll read_training(ai::Weights &) override { return ai::Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ai::ModelBank>, std::span<const ai::AutonomousInput>) override { return true; }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> output) override {
        for (auto &row : output) {
            row = {};
            row.heads[2 + static_cast<unsigned>(ai::Intent::Route)] = {20.f, 0.f};
            row.focus_logits[ai::autonomous_none] = row.goal_logits[ai::autonomous_none] = 20.f;
        }
        return ai::Poll::Ready;
    }
    std::string_view device() const override { return "Saltwake native episode lifecycle fixture; GPU unused"; }
};
}
int main(int argc, char **argv) {
    try {
        std::cout << std::unitbuf;
        if (argc != 2) throw std::runtime_error("Usage: curved_training_saltwake_tests ROOT");
        const auto assets = std::filesystem::path(argv[1]) / "assets";
        ai::Learner learner(ai::load_profiles(assets / "core/combat_ai.lua"), {}, std::make_unique<EpisodeCompute>(),
            {.weights = ai::WeightSet::AutonomousComplex});
        learner.mode(ai::Mode::Learn);
        struct Case { TrainingLesson lesson; unsigned cycle, side; };
        const Case cases[]{{TrainingLesson::SaltwakeGlaive, 0, 0}, {TrainingLesson::SaltwakeCannon, 0, 1},
            {TrainingLesson::SaltwakeCannon, 4, 0}, {TrainingLesson::SaltwakeCannon, 8, 1},
            {TrainingLesson::SaltwakeGlaive, 3, 1}, {TrainingLesson::SaltwakeOpen, 0, 0},
            {TrainingLesson::FrozenSaltwake, 0, 1}};
        for (const auto entry : cases) {
            std::cout << "Checking " << training_lesson_name(entry.lesson) << " cycle " << entry.cycle << '\n';
            const auto digest = learner.digest();
            auto episode = make_training_episode(assets,
                {.lesson = entry.lesson, .seed = 75021, .side = entry.side, .difficulty = 0, .cycle = entry.cycle}, learner);
            auto &world = episode->world(); world.set_fast_forward(true);
            auto metrics = episode->metrics();
            require(world.terrain().recipe().id == "saltwake:strait", "factory runs the actual native Saltwake scenario");
            require(world.combat && world.ai && !episode->finished(), "native battle opens before learner-controlled episode time");
            require(metrics.at("native_start_events") == 1 && metrics.at("simulation_seconds") == 0,
                    "one real native match-start event is observed and preparation is excluded from episode time");
            require(metrics.at("native_preparation_seconds").get<double>() >= 100., "factory preserves the ordinary native preparation rule");
            require(metrics.at("policy_error") == "" && metrics.at("combat_script_error") == "", "native mode and combat scripts prepare cleanly");
            require(world.combat_mode(entry.side) == (frozen_training_lesson(entry.lesson) ? ai::Mode::Frozen : ai::Mode::Learn) &&
                    world.combat_mode(1 - entry.side) == ai::Mode::Off, "same learner controls the selected side against native opponents");
            require(metrics.at("glaive_structure_damage") == nlohmann::json::array({0., 0.}) &&
                    metrics.at("cannon_combat_damage") == nlohmann::json::array({0., 0.}) &&
                    metrics.at("objective_rewards") == 0 && !metrics.at("staged_state_rewarded").get<bool>(),
                    "administrative staging never invents damage or objective credit");
            const bool ordinary = entry.lesson == TrainingLesson::SaltwakeOpen || entry.lesson == TrainingLesson::FrozenSaltwake;
            std::array<unsigned, 2> field{};
            for (const auto handle : world.actors()) if (const auto *actor = world.inspect(handle);
                actor && actor->role == ActorRole::Field && actor->faction >= 0 && actor->faction < 2) {
                ++field[actor->faction];
                if (ordinary) require(std::abs(actor->values.health() - actor->values.effective(Value::MaxHealth)) < 1e-6,
                                      "ordinary native opening keeps every field actor at full health");
            }
            require(field[0] == metrics.at("population_cap").get<unsigned>() && field[1] == field[0], "native roster population matches the mode rule");
            if (ordinary) {
                require(field[0] == 40 && metrics.at("staged_placements") == 0 && metrics.at("exercise") == "cold" &&
                        !metrics.at("warm_start_fallback").get<bool>(), "Open and Frozen episodes use untouched native 40 versus 40 starts");
            } else if (!metrics.at("warm_start_fallback").get<bool>() && entry.cycle != 3) {
                const auto *pilot = world.inspect(world.resolve(metrics.at("staged_pilot").get<RefId>()));
                const auto *station = world.inspect(world.resolve(metrics.at("staged_station").get<RefId>()));
                require(pilot && station && !pilot->vehicle && !station->driver && station->boardable,
                        "warm station begins unoccupied with a live independent field pilot");
                const double radius = world.catalog().units.at(pilot->base).radius;
                require(world.supported(pilot->position, radius) && world.position_clear(pilot->position, radius, pilot->handle),
                        "staged field pilot has actual native support and body clearance");
                require(world.autonomous_policy(pilot->handle) && !world.autonomous_policy(station->handle),
                        "unoccupied station receives no policy or native surrogate driver");
            } else if (metrics.at("warm_start_fallback").get<bool>()) {
                require(field[0] == 40 && metrics.at("staged_placements") == 0 &&
                        !metrics.at("fallback_reason").get<std::string>().empty() && !metrics.at("lesson_success").get<bool>(),
                        "unavailable environment staging reconstructs a clean stock match without warm success");
            }
            // A complete native resource timer verifies actual mode stepping in
            // the ordinary F8 factory, without substituting scoring or inputs.
            const unsigned steps = ordinary && entry.lesson == TrainingLesson::SaltwakeOpen ? 605 : 3;
            for (unsigned tick = 0; tick < steps; ++tick) episode->step();
            metrics = episode->metrics();
            require(metrics.at("simulation_seconds").get<double>() > 0 && metrics.at("native_start_events") == 1 &&
                    metrics.at("policy_error") == "" && metrics.at("combat_script_error") == "", "factory advances native battle and retains its event receipt");
            require(!metrics.at("match_complete").get<bool>() && metrics.at("winner") == -1,
                    "an incomplete horizon is never reported as a native match win");
            if (steps > 600) require(metrics.at("native_resource_ticks").get<unsigned>() >= 1, "ordinary stock F8 episode executes the real native resource event");
            if (frozen_training_lesson(entry.lesson)) require(learner.digest() == digest, "Frozen Saltwake preserves shared model weights");
            std::cout << metrics.dump() << '\n';
            episode.reset(); learner.end_world();
        }
        std::cout << "Saltwake native training episodes: " << assertions << " assertions passed; GPU unused\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Saltwake native training episodes: " << error.what() << '\n';
        return 1;
    }
}
