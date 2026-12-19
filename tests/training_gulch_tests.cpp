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
void check(bool value, const char *message) { if (!value) throw std::runtime_error(message); }
class NativeCommandFixture final : public ai::Compute {
    std::vector<ai::AutonomousOutput> output_;
  public:
    bool move_to_own_stand = false;
    bool submit_inference(std::span<const ai::ModelBank>, std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &, const ai::Weights &, std::span<const ai::Sequence>) override { return false; }
    ai::Poll read_training(ai::Weights &) override { return ai::Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ai::ModelBank>, std::span<const ai::AutonomousInput> inputs) override {
        if (!move_to_own_stand) return false;
        output_.assign(inputs.size(), {});
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            auto &output = output_[i];
            output.heads[2 + static_cast<unsigned>(ai::Intent::Route)] = {30.f, 0};
            output.focus_logits[ai::autonomous_none] = output.goal_logits[ai::autonomous_none] = 30.f;
            for (unsigned row = ai::autonomous_actor_rows; row < ai::autonomous_objects; ++row) {
                const auto &object = inputs[i].observation.objects[row];
                if (object[ai::AutoPresent] <= 0 || object[ai::AutoRelation] != 1 ||
                    object[ai::AutoStateBegin + static_cast<unsigned>(AutonomousKind::Stand)] <= 0) continue;
                const double forward = object[ai::AutoForward], right = object[ai::AutoRight], length = std::hypot(forward, right);
                if (length > .01) output.heads[1] = {
                    std::atanh(static_cast<float>(.8 * forward / length)), std::atanh(static_cast<float>(.8 * right / length))};
                output.goal_logits[ai::autonomous_none] = 0; output.goal_logits[row] = 30.f;
                break;
            }
        }
        return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> output) override {
        if (output.size() != output_.size()) return ai::Poll::Failed;
        std::ranges::copy(output_, output.begin()); return ai::Poll::Ready;
    }
    std::string_view device() const override { return "native training command fixture; no GPU"; }
};
struct Pose { std::string base; int side; h3::Vec point; };
std::vector<Pose> poses(const World &world) {
    std::vector<Pose> result;
    for (const auto body : world.actors()) if (const auto *actor = world.inspect(body); actor && actor->role == ActorRole::Field)
        result.push_back({actor->base, actor->faction, actor->position});
    return result;
}
void no_staged_outcome(const nlohmann::json &report) {
    for (const char *key : {"captures", "flag_takes", "flag_returns", "pickups"})
        check(report.at(key).at(0) == 0 && report.at(key).at(1) == 0, "Environment staging cannot manufacture an objective outcome");
    check(report.at("objective_rewards") == 0 && !report.at("lesson_success").get<bool>(), "Environment staging cannot manufacture a learning reward or success");
}
}

int main(int argc, char **argv) {
    try {
        std::cout << std::unitbuf;
        const auto root = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::current_path();
        const auto assets = root / "assets";
        auto backend = std::make_unique<NativeCommandFixture>(); auto *fixture = backend.get();
        ai::LearnerOptions options; options.weights = ai::WeightSet::AutonomousComplex;
        ai::Learner learner(ai::load_profiles(assets / "core/combat_ai.lua"), {}, std::move(backend), options);
        for (unsigned variant = 0; variant < 7; ++variant) {
            const TrainingEpisodeSpec spec{TrainingLesson::GulchFlags, 489057U + 2 * (variant % 2), variant % 2, variant % 4, variant};
            auto episode = make_gulch_training_episode(assets, spec, learner);
            auto report = episode->metrics(); no_staged_outcome(report);
            check(episode->world().population() == 20 && !episode->finished(), "Gulch warm episode keeps the complete native field roster");
            check(!report.at("warm_start_fallback").get<bool>() || report.at("cold_start").get<bool>(), "Placement unavailability produces a fresh ordinary match");
            episode->world().set_fast_forward(true);
            for (unsigned tick = 0; tick < 3; ++tick) episode->step();
            no_staged_outcome(episode->metrics());
            std::cout << "Gulch warm " << variant << ' ' << report.at("exercise").get<std::string>()
                      << " fallback=" << report.at("warm_start_fallback") << " passed\n";
            episode.reset(); learner.end_world();
        }
        std::vector<Pose> ordinary;
        const Terrain *cached = nullptr;
        {
            auto episode = make_gulch_training_episode(assets, {TrainingLesson::GulchOpen, 489057, 0, 3, 101}, learner);
            no_staged_outcome(episode->metrics());
            check(episode->metrics().at("cold_start") == true && episode->metrics().at("staged_placements") == 0,
                  "Open Gulch starts with ordinary rules and positions");
            ordinary = poses(episode->world()); cached = &episode->world().terrain();
        }
        learner.end_world();
        {
            auto episode = make_gulch_training_episode(assets, {TrainingLesson::FrozenGulch, 489057, 0, 3, 101}, learner);
            no_staged_outcome(episode->metrics());
            const auto frozen = poses(episode->world());
            check(frozen.size() == ordinary.size() && &episode->world().terrain() == cached, "Immutable native map data is reused for the paired seed");
            for (std::size_t i = 0; i < frozen.size(); ++i)
                check(frozen[i].base == ordinary[i].base && frozen[i].side == ordinary[i].side &&
                      episode->world().terrain().space().dist(frozen[i].point, ordinary[i].point) < 1e-7,
                      "Frozen Gulch uses the same ordinary role lineup and native spawn positions");
            check(episode->world().combat_mode(0) == ai::Mode::Frozen && episode->world().combat_mode(1) == ai::Mode::Off,
                  "Frozen evaluation freezes only its selected side against the native scripted side");
        }
        learner.end_world();
        fixture->move_to_own_stand = true;
        {
            auto episode = make_gulch_training_episode(assets, {TrainingLesson::GulchFlags, 489057, 0, 0, 1}, learner);
            check(!episode->metrics().at("warm_start_fallback").get<bool>(), "Delivery fixture has an admitted ordinary supported warm start");
            no_staged_outcome(episode->metrics());
            episode->world().set_fast_forward(true);
            for (unsigned tick = 0; tick < 1200 && !episode->finished(); ++tick) episode->step();
            const auto report = episode->metrics();
            check(report.at("lesson_success") == true && report.at("outcome_reason") == "flag_delivery" &&
                  report.at("captures").at(0).get<unsigned>() > 0 && report.at("objective_rewards").get<std::uint64_t>() > 0,
                  "A staged carrier earns success and real credit only after its native learned movement completes delivery");
            std::cout << "Gulch actual native delivery reward passed\n";
        }
        learner.end_world();
        std::cout << "Gulch native training episode checks passed\n";
        return 0;
    } catch (const std::exception &error) { std::cerr << "Gulch training: " << error.what() << '\n'; return 1; }
}
