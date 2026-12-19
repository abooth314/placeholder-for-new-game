#include "app/training_episode.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

using namespace curved;
namespace ai = curved::combat_ai;
namespace {
unsigned assertions = 0;
void require(bool value, const char *message) { ++assertions; if (!value) throw std::runtime_error(message); }
class EpisodeCompute final : public ai::Compute {
  public:
    bool submit_inference(std::span<const ai::ModelBank>, std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &, const ai::Weights &, std::span<const ai::Sequence>) override { return false; }
    ai::Poll read_training(ai::Weights &) override { return ai::Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ai::ModelBank>, std::span<const ai::AutonomousInput>) override { return true; }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> out) override {
        for (auto &row : out) { row = {}; row.heads[2] = {20.f, 0.f}; }
        return ai::Poll::Ready;
    }
    std::string_view device() const override { return "Native episode lifecycle fixture; GPU unused"; }
};
}

int main(int argc, char **argv) {
    try {
        std::cout << std::unitbuf;
        if (argc != 2) throw std::runtime_error("Usage: curved_training_episode_tests ROOT");
        const auto assets = std::filesystem::path(argv[1]) / "assets";
        const auto profiles = ai::load_profiles(assets / "core/combat_ai.lua");
        ai::Learner learner(profiles, {}, std::make_unique<EpisodeCompute>(), {.weights = ai::WeightSet::AutonomousComplex});
        learner.mode(ai::Mode::Learn);
        for (const auto lesson : {TrainingLesson::Foundations, TrainingLesson::MovingCombat, TrainingLesson::TeamCombat,
                                 TrainingLesson::SelfPlay, TrainingLesson::WaypostNear, TrainingLesson::WaypostOpen,
                                 TrainingLesson::FrozenCombat, TrainingLesson::FrozenWaypost}) {
            std::cout << "Checking " << training_lesson_name(lesson) << '\n';
            const auto digest = learner.digest();
            auto episode = make_training_episode(assets, {.lesson = lesson, .seed = 75021, .side = 1, .difficulty = 0, .cycle = 1}, learner);
            auto &world = episode->world();
            world.set_fast_forward(true);
            const bool drill = lesson == TrainingLesson::Foundations || lesson == TrainingLesson::MovingCombat;
            require(!episode->finished(), "new native episode begins unfinished");
            if (drill) {
                require(world.combat_drill() && world.combat_drill()->lanes().size() == ai::classes - 1 && !world.combat_drill()->shaped(),
                        "native drill includes all supported humanoids with no teacher shaping");
                require(world.combat_mode(0) == ai::Mode::Learn, "native drill attaches its trainee faction to the shared learner");
                for (const auto &lane : world.combat_drill()->lanes())
                    require(!world.catalog().units.at(lane.base).has(Capability::Siege), "nonmobile siege kit is kept out of unsupported aim lanes");
            } else {
                require(world.arena_match() && world.arena_match()->ready(), "all-class native Arena roster is admitted");
                std::array<std::set<std::string>, 2> classes;
                for (const auto actor_id : world.actors()) {
                    const auto *actor = world.inspect(actor_id);
                    if (actor->role != ActorRole::Field || actor->faction >= 2) continue;
                    classes[actor->faction].insert(actor->base);
                    const double radius = world.catalog().units.at(actor->base).radius;
                    require(world.supported(actor->position, radius) && world.position_clear(actor->position, radius, actor_id),
                            "every initial fighter has native support and body clearance");
                    if (frozen_training_lesson(lesson))
                        require(std::abs(actor->values.health() - actor->values.effective(Value::MaxHealth)) < 1e-6,
                                "ordinary Frozen episodes keep all initial fighters at full health");
                }
                for (const auto &team : classes) {
                    require(team.size() == ai::classes && team.contains("core:catapult") && team.contains("core:cleric"),
                            "every mixed episode covers all seven profiles, including native siege and support");
                }
                require(world.combat_mode(1) == (frozen_training_lesson(lesson) ? ai::Mode::Frozen : ai::Mode::Learn),
                        "competitive episode selects the requested Learn or Frozen side");
                require(world.combat_mode(0) == (lesson == TrainingLesson::SelfPlay ? ai::Mode::Learn : ai::Mode::Off),
                        "self-play learns on both sides while other competitive lessons keep the native scripted opponent");
            }
            auto before = episode->metrics();
            if (lesson == TrainingLesson::TeamCombat) {
                require(before.at("support_opportunities") == 1, "warm team combat admits an actual native support opportunity");
                const auto patient = world.inspect(world.resolve(before.at("support_patient").get<RefId>()));
                const auto healer = world.inspect(world.resolve(before.at("support_healer").get<RefId>()));
                require(patient && healer && patient->faction == 1 && healer->faction == 1 &&
                        patient->values.health() < .8 * patient->values.effective(Value::MaxHealth) &&
                        healer->values.health() >= .99 * healer->values.effective(Value::MaxHealth),
                        "native environment reset supplies a wounded ally and a healthy learning-side healer");
            }
            if (lesson == TrainingLesson::WaypostNear) require(before.at("curriculum_placements") == 2 * ai::classes,
                "near Waypost uses the same validated curriculum for all profile bodies");
            if (lesson == TrainingLesson::WaypostOpen || lesson == TrainingLesson::FrozenWaypost)
                require(before.at("curriculum_placements") == 0, "open and Frozen Waypost preserve ordinary deployments");
            for (unsigned tick = 0; tick < 3; ++tick) episode->step();
            const auto metrics = episode->metrics();
            require(metrics.at("simulation_seconds").get<double>() > 0 && metrics.at("team_scores").size() == 2 &&
                    metrics.at("team_healing").size() == 2 && metrics.at("captures").size() == 2 &&
                    metrics.at("per_class").is_object() && metrics.at("combat_script_error") == "",
                    "native episode steps expose actual mode metrics without script issues");
            if (frozen_training_lesson(lesson)) require(learner.digest() == digest, "Frozen episode never changes shared checkpoint weights");
            episode.reset();
            learner.end_world();
        }
        std::cout << "Native training episodes: " << assertions << " assertions passed; GPU unused\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Native training episodes: " << error.what() << '\n';
        return 1;
    }
}
