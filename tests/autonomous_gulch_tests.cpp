#include "ai/combat_learner.hpp"
#include "modes/gulch/match.hpp"
#include "modes/starting_area.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
namespace ai = curved::combat_ai;
namespace {
unsigned assertions = 0;
void require(bool value, const char *message) {
    ++assertions;
    if (!value) throw std::runtime_error(message);
}

// This is an observation-feedback oracle for native integration checks. It is
// deliberately confined to this test; it is not a trained gameplay policy.
class GulchControls final : public ai::Compute {
  public:
    AutonomousKind kind = AutonomousKind::Flag;
    unsigned key = 2, submissions = 0, observed_goals = 0;
    bool hold = false, use = true;
    std::vector<ai::AutonomousInput> inputs;
    bool submit_inference(std::span<const ai::ModelBank>, std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &, const ai::Weights &, std::span<const ai::Sequence>) override { return false; }
    ai::Poll read_training(ai::Weights &) override { return ai::Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ai::ModelBank>, std::span<const ai::AutonomousInput> batch) override {
        inputs.assign(batch.begin(), batch.end());
        ++submissions;
        return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> batch) override {
        for (unsigned actor = 0; actor < batch.size(); ++actor) {
            auto &out = batch[actor]; out = {};
            out.focus_logits.fill(-80.f); out.focus_logits.back() = 0.f;
            out.goal_logits.fill(-80.f); out.goal_logits.back() = 0.f;
            for (unsigned weapon = 0; weapon < ai::autonomous_weapons; ++weapon)
                out.heads[2 + weapon] = {weapon == 0 ? 80.f : -80.f, 0.f};
            const auto &observation = inputs[actor].observation;
            for (unsigned row = ai::autonomous_actor_rows; row < ai::autonomous_objects; ++row) {
                const auto &object = observation.objects[row];
                if (!object[ai::AutoPresent] || object[ai::AutoStateBegin + static_cast<unsigned>(kind)] < .5f ||
                    std::lround(object[ai::AutoIdLow] * 65536.f) != key)
                    continue;
                ++observed_goals;
                out.goal_logits[row] = 80.f;
                out.focus_logits[row] = 80.f;
                const float forward = object[ai::AutoForward], right = object[ai::AutoRight];
                const float distance = std::hypot(forward, right);
                if (!hold && distance > .15f) {
                    const float pace = std::clamp(distance / 4.f, .25f, .85f);
                    out.heads[1] = {std::atanh(std::clamp(pace * forward / distance, -.99f, .99f)),
                                    std::atanh(std::clamp(pace * right / distance, -.99f, .99f))};
                }
                if (use && object[ai::AutoUseEligible])
                    out.heads[2 + ai::autonomous_weapons + ai::AutoUse] = {80.f, 0.f};
                break;
            }
        }
        return ai::Poll::Ready;
    }
    std::string_view device() const override { return "Test-only Gulch observation feedback oracle"; }
};

void place(World &world, Handle actor, h3::Vec point) {
    const auto floor = world.walking_surface(point, point, .58);
    require(world.teleport(actor, floor.value_or(point)), "Gulch fixture admits a nearby supported staging position");
    require(world.terrain().space().dist(world.inspect(actor)->position, point) < .4,
            "nearby staging preserves the requested native storey");
}
template <class Predicate>
void until(gulch::Match &match, Predicate done, unsigned budget, const char *message) {
    for (unsigned tick = 0; tick < budget && !done(); ++tick) match.step();
    require(done(), message);
}
void goal(gulch::Match &match, GulchControls &controls, Handle runner, AutonomousKind kind, unsigned key) {
    controls.hold = true; controls.use = false; controls.kind = kind; controls.key = key;
    until(match, [&] { return match.world().autonomous_goal(runner) == autonomous_object_id(kind, key); },
          120, "the production learner publishes the requested persistent objective pointer");
    controls.hold = false;
}

void positive_flow(const std::filesystem::path &root) {
    const auto assets = root / "assets";
    const auto catalog = load_catalog(assets, {}, assets / "gulch", "gulch:timberline");
    LandscapeEvaluation landscape(catalog.landscape_content);
    const gulch::Battlefield field(catalog, 489057);
    auto backend = std::make_unique<GulchControls>(); auto *controls = backend.get();
    ai::Learner learner(ai::load_profiles(assets / "core/combat_ai.lua"), {}, std::move(backend),
                        {.weights = ai::WeightSet::AutonomousComplex});
    learner.mode(ai::Mode::Learn);
    gulch::Match match(catalog, field);
    auto &world = match.world();
    world.ai = false;
    match.watch();
    for (unsigned tick = 0; tick < battleground_preparation_ticks; ++tick) match.step();
    require(match.phase() == gulch::Phase::Battle, "native Gulch preparation opens a battle");
    Handle runner;
    for (const auto actor : world.actors()) {
        const auto *body = world.inspect(actor);
        if (!runner && body->faction == 0 && body->base == "core:archer") runner = actor;
        require(world.set_ai(actor, false), "the unrelated native roster is stationary for the bounded integration check");
    }
    require(bool(runner), "native Gulch roster provides its archer pilot");
    // Keep this test about physical objective commands and credit. Native value
    // admission removes unrelated jump/sprint/class-ability exploration, while
    // the production Learn sampler still supplies ordinary movement exploration.
    require(world.set_value(runner, Value::JumpSpeed, 0) && world.set_value(runner, Value::MaxStamina, 0) &&
            world.set_actor_value(runner, Value::FocusCurrent, 0) && world.set_value(runner, Value::FocusRegen, 0),
            "native budgets isolate objective movement and Use controls");
    const_cast<Actor *>(world.inspect(runner))->cooldown = 1000.;
    require(world.set_ai(runner, true), "the selected pilot retains normal native AI ownership");
    ai::FactionModes modes{}; modes[0] = ai::Mode::Learn;
    world.attach_combat_ai(&learner, modes);
    world.ai = world.combat = true;
    world.set_fast_forward(true);
    const auto &space = field.terrain.space();

    unsigned approaches = 0;
    const auto radius = world.catalog().units.at(world.inspect(runner)->base).radius;
    for (const auto &seen : world.controller_objects(runner)) {
        const auto &item = seen.object;
        if (item.kind != AutonomousKind::Flag && item.kind != AutonomousKind::Stand) continue;
        require(item.team >= 0 && item.team < 2 && space.dist(item.point, field.flags[item.team]) < .001,
                "the physical flag socket remains the interaction target");
        require(item.approach && world.supported(*item.approach, radius) &&
                world.position_clear(*item.approach, radius) &&
                space.dist(item.point, *item.approach) <= item.use_radius,
                "both teams expose supported, reachable floor goals for flag and stand routing");
        ++approaches;
    }
    require(approaches == 4, "both stands and both home flags have public floor approaches");
    place(world, runner, field.hall_point(1, 0., gulch::hall::floor, -3.5));
    const auto take_start = world.inspect(runner)->position;
    const double initial_take_range = space.dist(take_start, field.flags[1]);
    require(initial_take_range > 5., "flag-taking starts outside native Use reach");
    until(match, [&] { return match.flags()[1].carrier == runner; }, 450,
          "World-to-Learner autonomous motion and Use take the enemy flag");
    require(space.dist(take_start, world.inspect(runner)->position) > 1., "the pilot physically approaches before taking the flag");
    require(world.autonomous_objective_stats().uses_accepted > 0 && match.stats().takes == 1,
            "the native flag take is attributed to an admitted autonomous Use request");
    require(match.flags()[1].carrier_credit && match.flags()[1].carrier_credit.source == runner.ref &&
            learner.stats().objective_rewards >= 1, "actual Learn decision credit is retained for flag pickup");
    require(world.inspect(runner)->autonomous_outcome.accepted_triggers & (1U << ai::AutoUse),
            "the physical command receipt confirms native Use acceptance");
    const auto pickup_rewards = learner.stats().objective_rewards;
    std::cout << "Flag take: " << initial_take_range << " m initial range, "
              << space.dist(take_start, world.inspect(runner)->position) << " m accepted approach\n";

    goal(match, *controls, runner, AutonomousKind::Stand, 1);
    place(world, runner, field.hall_point(0, 0., gulch::hall::floor, -3.5));
    const auto capture_start = world.inspect(runner)->position;
    require(space.dist(capture_start, field.flags[0]) > 5., "capture approach starts outside the scoring radius");
    until(match, [&] { return match.scores()[0] == 1; }, 450,
          "autonomous movement into the selected home stand resolves native flag capture");
    require(space.dist(capture_start, world.inspect(runner)->position) > 1.5,
            "the carrier physically traverses into native capture range");
    require(match.flags()[0].state == gulch::FlagState::Resetting && match.flags()[1].state == gulch::FlagState::Resetting &&
            learner.stats().objective_rewards > pickup_rewards,
            "native capture resets both flags and rewards the retained carrier decision");
    std::cout << "Flag capture: " << space.dist(capture_start, world.inspect(runner)->position) << " m accepted approach\n";

    constexpr unsigned pickup = 4;
    goal(match, *controls, runner, AutonomousKind::Pickup, pickup + 1);
    const auto outside = field.terrain.surface(space.offset(field.pickups[pickup], 0., 0., 5.2, gulch::bases[0].yaw));
    place(world, runner, outside);
    const auto supply_start = world.inspect(runner)->position;
    const auto rewards_before_supply = learner.stats().objective_rewards;
    require(match.supply_available(pickup) && space.dist(supply_start, field.pickups[pickup]) > 4.,
            "native Fury supply begins available beyond physical contact reach");
    until(match, [&] { return !match.supply_available(pickup); }, 450,
          "autonomous physical movement crosses and collects the ground pickup");
    const auto *body = world.inspect(runner);
    require(space.dist(supply_start, body->position) > 2., "ground pickup requires real accepted native travel");
    require(body->values.effective(Value::DamageMultiplier) > 1.2 &&
            body->values.effective(Value::DamageTakenMultiplier) > 1.08 &&
            !world.objects()[field.pickup_models[pickup]].enabled,
            "native pickup contact applies Fury and hides the non-solid supply visual");
    require(learner.stats().objective_rewards > rewards_before_supply,
            "selecting and physically collecting the ground pickup credits its persistent goal decision");
    require(match.policy_error().empty() && world.combat_content_error().empty(),
            "positive autonomous Gulch flow reports no native rule or combat script issue");
    require(controls->submissions > 10 && controls->observed_goals > 10,
            "all three outcomes passed through repeated real World-to-Learner physical observations");
    std::cout << "Fury pickup: " << space.dist(supply_start, body->position) << " m accepted approach; "
              << learner.stats().objective_rewards << " credited objective outcomes\n";
}
}
int main(int argc, char **argv) {
    try {
        std::cout << std::unitbuf;
        if (argc != 2) throw std::runtime_error("Usage: curved_autonomous_gulch_tests ROOT");
        positive_flow(std::filesystem::path(argv[1]));
        std::cout << "Autonomous Gulch integration: " << assertions
                  << " assertions passed (test-only controls; not evidence of trained gameplay skill)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Autonomous Gulch integration: " << error.what() << '\n';
        return 1;
    }
}
