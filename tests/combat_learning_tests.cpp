#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#ifdef CURVED_TEST_COMBAT_GPU
#include "app/combat_gpu.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <random>
#include <sstream>
#include <stdexcept>
#include <thread>

using namespace curved;
using namespace curved::combat_ai;
namespace fs = std::filesystem;

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::uint64_t hash_bytes(std::span<const std::byte> bytes, std::uint64_t hash = 14695981039346656037ULL) {
    for (const auto byte : bytes)
        hash = (hash ^ std::to_integer<unsigned char>(byte)) * 1099511628211ULL;
    return hash;
}

auto training_fixture() {
    auto batch = std::make_unique<std::array<Sequence, training_batch>>();
    for (unsigned b = 0; b < batch->size(); ++b)
        for (unsigned i = b % 3; i < sequence_steps - (b % 2); ++i) {
            auto &step = (*batch)[b][i];
            for (unsigned f = 0; f < NeutralContacts; ++f)
                step.observation[f] = std::sin(.1f * static_cast<float>(f + i * 4 + b));
            step.observation[LifeSeed] = .125f * (2.f * b - 7.f);
            step.observation[OwnCombat] = (i + b) % 4 == 0 ? -.5f : .1f + .025f * i;
            step.observation[OwnWaterReal] = .4f + .01f * i;
            step.observation[OwnWaterImaginary] = .7f - .01f * b;
            step.observation[SearchFriendlyCount] = .02f * (b + 1);
            step.observation[SearchHostileCount] = .03f * (i + 1);
            step.observation[SearchNeutralCount] = .005f * (b + i + 1);
            for (unsigned c = 0; c < contact_count; ++c) {
                step.observation[contact_offset(c) + Present] = (c + b) % 3 != 0;
                step.observation[contact_offset(c) + CurrentTarget] = c == contacts_per_side;
                step.observation[contact_offset(c) + ContactCombat] = (c + i) % 2 == 0 ? -.6f : .4f;
                step.observation[contact_offset(c) + Relation] = c < contacts_per_side ? 1.f : -1.f;
                step.observation[contact_offset(c) + KnownDead] = 0.f;
            }
            step.observation[TargetYawCos] = std::cos(step.observation[TargetYawError] * std::numbers::pi_v<float>);
            step.observation[TargetYawSin] = std::sin(step.observation[TargetYawError] * std::numbers::pi_v<float>);
            step.observation[LookYawCos] = std::cos(step.observation[AimYawError] * 1.57f);
            step.observation[LookYawSin] = std::sin(step.observation[AimYawError] * 1.57f);
            step.observation[OwnMounted] = (i + b) % 3 == 0;
            step.observation[OwnMountCasting] = (i + b) % 3 == 1;
            step.observation[OwnMountRemaining] = step.observation[OwnMountCasting] * .7f;
            step.observation[OwnMountAvailable] = (i + b) % 3 == 2;
            std::ranges::copy(default_search_controls, step.observation.begin() + SearchNearReal);
            const unsigned requested = (i + b) % 4;
            // Ensure a legal ally and hostile on every sample for the request head.
            step.observation[contact_offset(0) + Present] = 1.f;
            step.observation[contact_offset(contacts_per_side) + Present] = 1.f;
            step.sense = std::array{0U, 1U, 1U + contact_count + contacts_per_side, sense_actions}[requested];
            if (requested) {
                step.observation[contact_offset(contacts_per_side + 3) + Present] = 1.f;
                step.observation[contact_offset(contacts_per_side) + Visible] = 1.f;
                step.observation[contact_offset(contacts_per_side + 3) + Visible] = 1.f;
                step.focus_mask = (1U << 1) | (1U << 4) | (requested == 3 ? 0U : 1U);
                step.focus = std::array{focus_actions, 0U, 1U, 4U}[requested];
            }
            for (auto first : {PositiveEffects, NegativeEffects, SensePositiveEffects, SenseNegativeEffects})
                for (unsigned slot = 0; slot < observed_effects_per_side; ++slot)
                    step.observation[first + slot * EffectFeatures + EffectStacks] = slot < 2 ? .25f : 0.f;
            step.mask = 15U | (1U << ability_action(2));
            step.action = (b + i) % 5 == 4 ? ability_action(2) : (b + i) % 4;
            constexpr auto aim_left = aim_score(Intent::AimLeft), aim_right = aim_score(Intent::AimRight);
            if (requested != 3) {
                step.aim_mask = (1U << (aim_left - hold_aim)) | (1U << (aim_right - hold_aim));
                step.aim = requested == 1 ? aim_left : hold_aim;
            }
            if (requested == 0)
                step.practice_action = b % 2 ? 2U : aim_right;
            step.reward = (i + b) % 3 == 0 ? .4f : -.2f;
            step.discount = i + 1 < sequence_steps - (b % 2) ? .97f : 0;
        }
    return batch;
}

void contact_context_inputs() {
    const auto weights = std::make_unique<Weights>();
    (*weights)[contact_encoder_offset + HealthFraction] = 1.f;
    NetworkInput input;
    const auto set = [&](unsigned slot, float health, float range, bool visible, bool target) {
        auto *row = input.observation.data() + contact_offset(slot);
        row[Present] = 1.f;
        row[Visible] = visible;
        row[CurrentTarget] = target;
        row[HealthFraction] = health;
        row[Range] = range;
        row[Relation] = slot < contacts_per_side ? 1.f : -1.f;
    };
    set(0, .5f, .01f, true, true);
    set(contacts_per_side, .5f, .4f, true, true);
    set(contacts_per_side + 1, .125f, .05f, false, false);
    set(contacts_per_side + 2, .875f, .3f, true, false);
    set(contacts_per_side + 3, .25f, .2f, true, false);
    NetworkLayers layers;
    infer(*weights, input, &layers);
    require(layers.dense_input[contact_context_offset] == .5f &&
            layers.dense_input[contact_context_offset + contact_width] == .25f &&
            layers.dense_input[scalar_features + contact_width] == .4375f,
            "contact context did not retain the current target and nearest other visible enemy alongside the pool");
    input.observation[contact_offset(contacts_per_side) + Visible] = 0.f;
    input.observation[contact_offset(contacts_per_side + 3) + Visible] = 0.f;
    infer(*weights, input, &layers);
    require(layers.dense_input[contact_context_offset] == 0.f &&
            layers.dense_input[contact_context_offset + contact_width] == .875f,
            "a hidden contact occupied the dedicated visible slots");
}

void alignment_objective() {
    constexpr unsigned right = aim_score(Intent::AimRight) - hold_aim;
    constexpr unsigned mask = 1U | (1U << right);
    const auto reference = geometric_aim_scores(.20f, 0.f);
    NetworkOutput biased;
    biased.scores[hold_aim] = 100.f;
    biased.scores[hold_aim + right] = -100.f;
    require(best_aim(policy_aim_scores(biased, reference, AimObjective::Alignment), mask) == hold_aim + right &&
            best_aim(policy_aim_scores(biased, reference, AimObjective::Fixed), mask) == hold_aim + right &&
            best_aim(policy_aim_scores(biased, reference, AimObjective::Combat), mask) == hold_aim,
            "alignment should keep a clearly better turn legal and preferred despite extreme learned scores");

    const auto weights = std::make_unique<Weights>();
    auto sequence = std::make_unique<Sequence>();
    const std::span<const Sequence> batch(sequence.get(), 1);
    auto &step = (*sequence)[burn_in];
    step.mask = 1;
    step.action = 0;
    step.aim_mask = mask;
    step.aim = hold_aim;
    step.aim_objective = AimObjective::Alignment;
    step.aim_targets = reference;
    step.reward = .75f;
    const auto scratch = std::make_unique<TrainingScratch>();
    constexpr auto aim_bias = score_row_offset(hold_aim + right) + width;
    constexpr auto action_bias = output_offset + width;
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 1.f, nullptr) &&
            scratch->candidate[action_bias] > 0 && scratch->candidate[aim_bias] > 0,
            "the separate target follows every legal turn, including unchosen turns");
    const float aim_update = scratch->candidate[aim_bias];
    step.reward = -.75f;
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 1.f, nullptr) &&
            scratch->candidate[action_bias] < 0 && scratch->candidate[aim_bias] == aim_update,
            "combat reward changed the direct gradient for the aim head");
    step.aim_objective = AimObjective::Fixed;
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 1.f, nullptr) &&
            std::equal(weights->begin() + aim_offset, weights->end(), scratch->candidate.begin() + aim_offset),
            "the fixed-aim control changed the aim head");
}

void fourier_aim_learning() {
    const auto &spec = combat_model(WeightSet::GrokfastFourierAim);
    const unsigned base = network_layout(spec.size).parameters;
    const unsigned frequencies = fourier_aim_inputs * fourier_aim_frequencies;
    std::vector<float> weights(spec.parameters_per_class()), gradient(weights.size()), candidate(weights.size()), average;
    const auto branch = [&](const auto &bank) { return std::span(bank).subspan(base); };
    initialize_fourier_aim(std::span(weights).subspan(base), 817);
    const auto sequence = std::make_unique<Sequence>();
    auto &step = (*sequence)[burn_in];
    step.mask = 1;
    step.action = 0;
    step.aim_mask = (1U << aim_choices) - 1;
    step.aim_objective = AimObjective::Fourier;
    step.aim_targets = {.7f, -.55f};
    step.observation[TargetBearingSin] = .8f;
    step.observation[TargetBearingCos] = .6f;
    step.observation[TargetPitchError] = -.2f;
    step.observation[TargetRange] = .4f;
    step.observation[TargetVelocityRight] = .5f;
    const auto reference = geometric_aim_scores(.3f, -.2f);
    const auto scores = [&](const auto &bank) { return fourier_aim_scores(reference, branch(bank), step.observation); };
    require(scores(weights) == reference &&
            std::ranges::any_of(branch(weights).first(frequencies), [](float weight) { return weight != 0; }),
            "Fourier aim did not seed a usable branch with a zero starting correction");

    CpuTrainingWorkers workers;
    const std::span<const Sequence> batch(sequence.get(), 1);
    const auto train_branch = [&](const auto &online) {
        return train_cpu_network(spec.size, online, weights, batch, gradient, candidate, .35f, &average, &workers);
    };
    require(train_branch(weights), "Fourier aim training rejected a finite example");
    constexpr unsigned right = aim_score(Intent::AimRight) - hold_aim, up = aim_score(Intent::AimUp) - hold_aim;
    const auto changed = scores(candidate);
    require(changed[right] > reference[right] && changed[up] < reference[up] && changed[0] == reference[0] &&
            std::ranges::equal(std::span(weights).first(base + frequencies), std::span(candidate).first(base + frequencies)),
            "Fourier aim's first step did not update its output projection as expected");
    const auto first_update = candidate;
    require(train_branch(first_update) &&
            !std::ranges::equal(branch(first_update).first(frequencies), branch(candidate).first(frequencies)),
            "Fourier aim frequencies could not learn after the output projection moved");
}

void complex_recurrence() {
    constexpr auto base = network_layout(NetworkSize::Cells384);
    constexpr unsigned first_cell = base.memory_width - base.extra_width;
    constexpr unsigned stride = base.width + base.extra_width + 1;
    constexpr unsigned branch = base.extra_lstm_offset + base.extra_lstm_parameters;
    constexpr unsigned forget_bias = branch + (base.extra_width + 1) * stride - 1;
    constexpr unsigned candidate_bias = forget_bias + base.extra_width * stride;
    std::vector<float> initial(base.parameters);
    initial[base.decide_offset + first_cell] = .9f;
    initial[base.decide_offset + first_cell + 1] = -.7f;
    initial[base.decide_offset + base.memory_width] = .3f;
    initial[base.output_offset] = .8f;
    initial[candidate_bias] = .2f;
    initial[candidate_bias + stride] = -.15f;

    const auto replay = std::make_unique<Sequence>();
    for (unsigned t = burn_in; t < burn_in + 4; ++t) {
        auto &sample = (*replay)[t];
        sample.action = 0;
        sample.mask = 1;
        sample.reward = .5f;
        // With no visible focus, the residual uses the nearest visible hostile.
        auto *row = sample.observation.data() + contact_offset(contacts_per_side);
        row[Present] = row[Visible] = 1.f;
        row[Relation] = -1.f;
        row[Forward] = .35f;
        row[Right] = .2f + .1f * (t - burn_in);
        row[VelocityForward] = .3f;
        row[VelocityRight] = -.12f;
    }
    const auto loss = [&](NetworkSize size, std::span<const float> weights) {
        std::array<float, base.memory_width> hidden{}, cell{};
        double total = 0;
        for (unsigned t = burn_in; t < burn_in + 4; ++t) {
            const auto &sample = (*replay)[t];
            const auto scores = infer_cpu_network(size, weights, NetworkInput{.observation = sample.observation}, hidden, cell);
            const double error = double(scores.scores[sample.action]) - sample.reward;
            total += .5 * error * error;
        }
        return total;
    };
    const auto reference = loss(NetworkSize::Cells384, initial);
    const std::span<const Sequence> batch(replay.get(), 1);
    CpuTrainingWorkers workers;
    for (const auto size : {NetworkSize::ComplexCartesian384, NetworkSize::ComplexBearing384}) {
        auto weights = initial;
        weights.resize(network_layout(size).parameters);
        require(loss(size, weights) == reference, "zero complex weights changed the real recurrent policy");

        constexpr std::array coefficients{.16f, .21f, -.13f, -.18f, .14f};
        std::ranges::copy(coefficients, weights.begin() + base.base_parameters);
        std::vector<float> gradient(weights.size());
        workers.batch_gradient(size, weights, weights, batch, gradient);
        const auto compare = [&](unsigned index) {
            constexpr float epsilon = .001f;
            const float original = weights[index];
            weights[index] = original + epsilon;
            const double high = loss(size, weights);
            weights[index] = original - epsilon;
            const double low = loss(size, weights);
            weights[index] = original;
            const double derivative = (high - low) / (2 * epsilon);
            require(std::abs(derivative) > 1e-4 && std::abs(derivative - gradient[index]) < 3e-5,
                    "complex recurrence gradient differed from finite differences");
        };
        for (unsigned i = 0; i < coefficients.size(); ++i)
            compare(base.base_parameters + i);
        compare(forget_bias);
        compare(candidate_bias);

        std::vector<float> candidate(weights.size()), average;
        require(train_cpu_network(size, weights, weights, batch, gradient, candidate, .35f, &average, &workers) &&
                !std::ranges::equal(std::span(weights).subspan(base.base_parameters), std::span(candidate).subspan(base.base_parameters)) &&
                loss(size, candidate) < loss(size, weights), "Grokfast did not train the complex recurrent coefficients");
    }
}

void test_cell(const fs::path &root, const Profiles &profiles) {
    const auto assets = root / "assets";
    auto catalog = load_catalog(assets, {}, assets / "testingroom");
    author_combat_drill(catalog);
    const CombatDrillOptions options;
    auto recipe = combat_drill_recipe(catalog.factions.size(), options);
    const auto radius = recipe.curvature_radius;
    const Terrain terrain(std::move(recipe), 17431, radius);
    const auto props = combat_drill_props(terrain, options);
    Learner learner(profiles, {});
    learner.mode(Mode::Learn);
    World world(catalog, terrain, false, 64, std::span<const PropPlacement>{props}, false);
    FactionModes modes{};
    modes[0] = Mode::Learn;
    world.attach_combat_ai(&learner, modes);
    world.start_combat_drill(options);
    const auto &cell = *world.combat_drill();
    require(cell.lanes().size() == 12, "default cell did not admit the six classes simultaneously");
    const auto prior = cell.lanes().front().trainee;
    const auto &space = terrain.space();
    std::array<unsigned, 2> elevation_quadrants{};
    const auto check_geometry = [&](const CombatDrill::Lane &lane) {
        if (lane.setup == DrillSetup::Behind)
            require(std::abs(lane.initial_bearing) >= 2.65, "rear target did not start behind the trainee");
        if (lane.setup == DrillSetup::Above)
            require(lane.elevation > .45, "uphill target did not start above the trainee");
        if (lane.setup == DrillSetup::Below)
            require(lane.elevation < -.45, "downhill target did not start below the trainee");
        if (lane.setup == DrillSetup::Level || lane.setup == DrillSetup::Behind) {
            require(std::abs(lane.elevation) < .01, "level starting positions had different heights");
        } else {
            const auto from = world.inspect(lane.trainee)->position;
            const auto to = world.inspect(lane.target)->position;
            require(terrain.legal(from) && terrain.legal(to), "elevation practice spawned off walkable ground");
            const auto frame = space.frame(from);
            const auto delta = space.log(from, to);
            const unsigned quadrant = (space.dot(delta, frame.east) > 0) + 2 * (space.dot(delta, frame.north) > 0);
            elevation_quadrants[lane.setup == DrillSetup::Below] |= 1U << quadrant;
        }
    };
    std::vector<std::optional<double>> opening_headings(cell.lanes().size());
    double slowest_pace = 10., fastest_pace = 0.;
    bool paused_after_moving = false, changed_axis = false;
    for (const auto &lane : cell.lanes())
        check_geometry(lane);
    for (unsigned tick = 0; tick < 8 * 8 * 30; ++tick) {
        const auto round = cell.round();
        world.step();
        world.clear_sounds();
        if (cell.round() != round) {
            std::ranges::fill(opening_headings, std::nullopt);
            for (const auto &lane : cell.lanes())
                check_geometry(lane);
        }
        for (std::size_t i = 0; i < cell.lanes().size(); ++i) {
            const auto &lane = cell.lanes()[i];
            const auto *target = lane.target_route ? world.inspect(lane.target) : nullptr;
            if (!target)
                continue;
            if (world.externally_controlled(lane.target))
                require(!world.ai_enabled(lane.target) && (!target->moving || target->manual_intent),
                        "Practice target replaced the drill's route with ordinary combat movement");
            auto &opening = opening_headings[i];
            const double pace = target->values.effective(Value::MoveSpeed);
            if (target->values.velocity > .25) {
                slowest_pace = std::min(slowest_pace, pace);
                fastest_pace = std::max(fastest_pace, pace);
                const auto frame = space.frame(target->position);
                const double yaw = std::atan2(space.dot(target->velocity_tangent, frame.east),
                                              space.dot(target->velocity_tangent, frame.north));
                if (!opening)
                    opening = yaw;
                changed_axis |= std::abs(std::remainder(yaw - *opening, std::numbers::pi)) > .5;
            } else if (opening && pace == 0.) {
                paused_after_moving = true;
            }
        }
        if (tick + 1 == 8 * 30) {
            bool guided_hit = false;
            for (const auto &lane : cell.lanes()) {
                guided_hit |= lane.totals().hits > 0;
                const auto &score = lane.score();
                require(score.rounds == 0 && score.attempts == 0 && score.hits == 0 &&
                            score.judgments == 0 && score.sneaks == 0 && score.openings == 0 && score.vanishes == 0,
                        "guided demonstration contributed to the scoreboard");
            }
            require(cell.demonstrating() && guided_hit, "guided round did not actually land a hit");
        }
    }
    require(cell.round() == 8 && !world.inspect(prior) && world.inspect(cell.lanes().front().trainee),
            "cell did not replace the actors when it reset the round");
    require(elevation_quadrants[0] == 15 && elevation_quadrants[1] == 15,
            "uphill and downhill starts did not both cover all four compass quadrants");
    require(paused_after_moving && changed_axis && fastest_pace - slowest_pace > 1.5,
            "moving targets did not vary actual movement direction, pace and pauses");
    unsigned tracking = 0, judgment = 0, ambush = 0;
    for (const auto &lane : cell.lanes()) {
        const auto total = lane.totals();
        require(total.hits > 0 && total.hits <= total.attempts && total.turns_rewarded > 0,
                "cell lane had invalid or missing native combat results");
        for (const auto setup : drill_setups) {
            const auto result = lane.totals(setup);
            const auto &independent = lane.independent[static_cast<unsigned>(DrillDistractions::Off)][static_cast<unsigned>(setup)];
            require(result.rounds == 2 && independent.rounds == 1 && independent.decisions > 0,
                    "each setup should have one scored round and one demonstration");
        }
        require(lane.skill != DrillSkill::Tracking || total.moving_decisions > 40, "tracking target did not walk");
        if (lane.skill == DrillSkill::Tracking) {
            require(total.rounds_with_moving_hit > 0 && total.rounds_with_moving_hit <= total.moving_hits &&
                        total.moving_hits <= total.hits,
                    "tracking did not record moving hits");
        } else {
            require(total.moving_hits == 0, "stationary practice recorded moving hits");
        }
        require(!total.friendly_contact_decisions && !total.multiple_hostile_decisions && !total.projectile_threat_decisions,
                "isolated rounds received other lanes' contacts");
        tracking += lane.skill == DrillSkill::Tracking;
        if (lane.skill == DrillSkill::Judgment) {
            require(total.judgments > 0 && total.judgments == total.hits, "Judgment outcomes were not recorded");
            ++judgment;
        }
        if (lane.skill == DrillSkill::Ambush) {
            require(total.sneaks > 0 && total.openings > 0 && total.vanishes > 0,
                    "ambush drill did not enter Sneak, land a surprise hit and use Vanish");
            ++ambush;
        }
    }
    require(tracking == 2 && judgment == 1 && ambush == 1, "default cell missed a requested lesson");
    const auto last_trainee = cell.lanes().front().trainee;
    world.set_combat_drill_setup(DrillSetup::Behind);
    world.set_combat_drill_distractions(DrillDistractions::Contacts);
    require(world.inspect(last_trainee) != nullptr && cell.round() == 8 && cell.active_distractions() == DrillDistractions::Off,
            "selecting a setup or distractions cut the round short");
    world.step();
    require(cell.round() == 9 && !world.inspect(last_trainee) && cell.active_distractions() == DrillDistractions::Contacts,
            "focused setup and distractions did not begin on the next round");
    for (const auto &lane : cell.lanes()) {
        require(lane.setup == DrillSetup::Behind && lane.score().rounds == 0 &&
                    world.inspect(lane.ally.actor) && world.inspect(lane.other_enemy.actor),
                "contacts must have their own scoreboard and two extra bodies per lane");
        check_geometry(lane);
    }
    const auto &first = cell.lanes().front();
    const auto ally = first.ally.actor;
    const auto start = world.inspect(ally)->position;
    for (unsigned tick = 1; tick < 8 * 30; ++tick) {
        world.step();
        world.clear_sounds();
    }
    const auto contacts = first.totals(DrillSetup::Behind);
    require(world.inspect(ally) && terrain.space().dist(start, world.inspect(ally)->position) > .8 &&
                contacts.friendly_contact_decisions > 0 && contacts.multiple_hostile_decisions > 0,
            "native moving contacts did not reach the bot's observation");

    world.set_combat_drill_distractions(DrillDistractions::LiveFire);
    world.step();
    require(cell.round() == 10 && !cell.demonstrating() && !world.inspect(ally) &&
                std::ranges::all_of(world.objects(), [](const auto &prop) { return prop.enabled; }),
            "live fire did not start an unassisted round with native cover");
    for (unsigned tick = 1; tick < 8 * 30; ++tick) {
        world.step();
        world.clear_sounds();
    }
    require(std::ranges::any_of(cell.lanes(), [](const auto &lane) { return lane.score().projectile_threat_decisions > 0; }),
            "live fire did not expose any real incoming projectiles");
    require(std::ranges::all_of(cell.lanes(), [](const auto &lane) {
                const auto &v=lane.score();
                return v.moving_hits<=v.hits && v.rounds_with_moving_hit==unsigned(v.moving_hits>0);
            }) && std::ranges::any_of(cell.lanes(), [](const auto &lane) { return lane.score().moving_hits>0; }),
            "live fire dropped actual moving hits or duplicated moving rounds");
    world.set_combat_drill_distractions(DrillDistractions::Off);
    world.step();
    require(cell.round() == 11 && std::ranges::none_of(world.objects(), [](const auto &prop) { return prop.enabled; }) &&
                world.actors().size() == 24 && world.runes().empty(),
            "returning to isolated practice left live-fire bodies, cover or effects");
}

void grokfast_training() {
    const auto weights = std::make_unique<Weights>();
    auto sequence = std::make_unique<Sequence>();
    const std::span<const Sequence> batch(sequence.get(), 1);
    auto &step = (*sequence)[burn_in];
    step.mask = 1;
    step.action = 0;
    step.reward = .2f;
    const unsigned bias = output_offset + width;
    const auto scratch = std::make_unique<TrainingScratch>();
    const auto average = std::make_unique<std::optional<Weights>>();
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 1.f, average.get()) && average->has_value(),
            "Grokfast failed to collect its first gradient");
    const float first = scratch->candidate[bias];
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 3.f, nullptr) && first > 0.f &&
            std::abs(first - scratch->candidate[bias]) < 1e-7f,
            "Grokfast did not initialize from its first batch gradient");

    step.reward = -.2f;
    require(train_cpu_batch(*weights, *weights, batch, *scratch, 1.f, average.get()) &&
            std::abs(average->value()[bias] + .192f) < 1e-6f &&
            std::abs(scratch->candidate[bias] - .184f * learning_rate) < 1e-7f,
            "Grokfast lost the signed history when the raw gradient reversed");
}

void parallel_replay_update() {
    constexpr auto size = NetworkSize::Cells384;
    constexpr auto count = network_layout(size).parameters;
    std::vector<float> online(count), target(count), gradient(count), expected(count), actual(count);
    std::vector<float> serial_average, parallel_average;
    initialize_cpu_weights(size, online, 517);
    initialize_cpu_weights(size, target, 971);
    auto batch = training_fixture();
    CpuTrainingWorkers workers;
    for (unsigned update = 0; update != 2; ++update) {
        require(train_cpu_network(size, online, target, *batch, gradient, expected, .35f, &serial_average) &&
                    train_cpu_network(size, online, target, *batch, gradient, actual, .35f, &parallel_average, &workers),
                "expanded replay gradient was rejected");
        for (unsigned i = 0; i < count; ++i)
            if (!(std::abs(expected[i] - actual[i]) < 2e-6f &&
                  std::abs(serial_average[i] - parallel_average[i]) < 2e-6f))
                throw std::runtime_error("parallel replay did not match the serial weights and Grokfast mean");
        online.swap(expected);
    }
}

void network() {
    std::array<float, 16> bounds{-4.f, 4.f};
    require(valid_weights(bounds), "inclusive weight bounds rejected a valid bank");
    for (const float invalid : {std::nextafter(4.f, 5.f), std::nextafter(-4.f, -5.f),
                               std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        bounds.back() = invalid;
        require(!valid_weights(bounds), "weight validation accepted an invalid component");
    }
    const auto weights = initial_weights(91);
    NetworkInput input;
    constexpr unsigned turn_options = (1U << aim_choices) - 1;
    require(best_aim(infer(weights, input), turn_options) == hold_aim, "centered aim should begin at hold");
    input.observation[TargetYawError] = .2f;
    input.observation[TargetYawCos] = std::cos(.2f * std::numbers::pi_v<float>);
    input.observation[TargetYawSin] = std::sin(.2f * std::numbers::pi_v<float>);
    require(best_aim(infer(weights, input), turn_options) == aim_score(Intent::AimRight),
            "the initialized aim head should turn toward a target on the right");
    input.observation.fill(.5f);
    const auto first = infer(weights, input);
    input.observation[LifeSeed] = -.5f;
    input.observation[OwnCombat] = -1.f;
    NetworkLayers layers;
    const auto changed_seed = infer(weights, input, &layers);
    require(layers.dense_input[compact_layout.life_seed_column()] == -.5f &&
                layers.dense_input[compact_layout.combat_column()] == -1.f && changed_seed.scores == first.scores &&
                changed_seed.memory.hidden == first.memory.hidden && changed_seed.memory.cell == first.memory.cell,
            "the encoder should receive both actor inputs without changing the initialized policy");
    input.memory = first.memory;
    const auto second = infer(weights, input);
    require(first.scores != second.scores && best_action(second, 1U << 3) == 3 &&
            best_action(second, 1U << ability_action(2)) == ability_action(2), "recurrent state or action mask failed");
    const auto batch = training_fixture();
    const auto next = train(weights, weights, *batch);
    require(next != weights && std::all_of(next.begin(), next.end(), [](float x) { return std::isfinite(x); }),
            "training produced no finite weight update");
    bool seed_updated = false, combat_updated = false, contact_combat_updated = false;
    bool mount_updated = false, contact_mount_updated = false;
    for (unsigned row = 0; row < width; ++row) {
        const auto seed_weight = row * (encoded_features + 1) + compact_layout.life_seed_column();
        const auto combat_weight = row * (encoded_features + 1) + compact_layout.combat_column();
        seed_updated |= next[seed_weight] != weights[seed_weight];
        combat_updated |= next[combat_weight] != weights[combat_weight];
        const unsigned mount_column = compact_layout.perception_column() + contact_width + circular_features +
                                      OwnMounted - SearchNearReal;
        const auto mount_weight = row * (encoded_features + 1) + mount_column;
        mount_updated |= next[mount_weight] != weights[mount_weight];
    }
    for (unsigned row = 0; row < contact_width; ++row) {
        const auto weight = contact_encoder_offset + row * (contact_features + 1) + ContactCombat;
        contact_combat_updated |= next[weight] != weights[weight];
        const auto mount_weight = contact_encoder_offset + row * (contact_features + 1) + ContactMounted;
        contact_mount_updated |= next[mount_weight] != weights[mount_weight];
    }
    const auto negative_seed = infer(next, input);
    input.observation[LifeSeed] = .5f;
    require(seed_updated && infer(next, input).scores != negative_seed.scores,
            "replay did not train the life seed weights");
    const auto outside_combat = infer(next, input);
    input.observation[OwnCombat] = .55f;
    require(combat_updated && infer(next, input).scores != outside_combat.scores,
            "replay did not learn to use the combat duration input");
    require(contact_combat_updated, "replay did not train the contact combat duration input");
    require(mount_updated && contact_mount_updated, "replay did not learn the self and contact mount inputs");
    const auto aim_right_row = score_row_offset(aim_score(Intent::AimRight));
    require(next[aim_offset + width] != weights[aim_offset + width] &&
            next[aim_right_row + width + 1] != weights[aim_right_row + width + 1],
            "aim hold and aim demonstrations did not receive training credit");
    require(!std::equal(weights.begin(), weights.begin() + lstm_offset, next.begin()) &&
            !std::equal(weights.begin() + lstm_offset, weights.begin() + decide_offset, next.begin() + lstm_offset),
            "backpropagation did not reach the input encoder and LSTM");
    for (unsigned slot = 0; slot < contact_context_count; ++slot) {
        bool changed = false;
        for (unsigned row = 0; row < width; ++row) {
            const auto first = row * (encoded_features + 1) + contact_context_offset + slot * contact_width;
            changed |= !std::equal(weights.begin() + first, weights.begin() + first + contact_width, next.begin() + first);
        }
        require(changed, "backpropagation did not train a dedicated contact input");
    }
    require(!std::equal(weights.begin() + contact_encoder_offset, weights.begin() + effect_encoder_offset,
                        next.begin() + contact_encoder_offset),
            "backpropagation did not reach the contact encoder");
    require(!std::equal(weights.begin() + effect_encoder_offset, weights.begin() + sense_offset,
                        next.begin() + effect_encoder_offset),
            "backpropagation did not reach the effect encoder");
    for (unsigned branch : {extra_lstm_offset, extra_lstm_offset + extra_lstm_parameters})
        require(!std::equal(weights.begin() + branch, weights.begin() + branch + extra_lstm_parameters,
                            next.begin() + branch), "backpropagation did not reach an additional LSTM branch");
    constexpr unsigned sense_kind_parameters = (1 + sense_key_features) * (width + 1);
    for (unsigned kind : {sense_offset + width + 1, sense_offset + width + 1 + sense_kind_parameters})
        require(!std::equal(weights.begin() + kind, weights.begin() + kind + sense_kind_parameters,
                            next.begin() + kind), "training did not reach an active sensing request head");
    const auto last_output = output_offset + ability_action(2) * (width + 1);
    require(!std::equal(weights.begin() + last_output, weights.begin() + contact_encoder_offset,
                        next.begin() + last_output), "training did not reach the third extra ability");
    bool target_side_updated = false, contact_side_updated = false;
    for (unsigned i = 0; i < width; ++i) {
        const auto weight = i * (encoded_features + 1) + EnemyFacingSide;
        target_side_updated |= next[weight] != weights[weight];
    }
    for (unsigned i = 0; i < contact_width; ++i) {
        const auto weight = contact_encoder_offset + i * (contact_features + 1) + FacingSide;
        contact_side_updated |= next[weight] != weights[weight];
    }
    require(target_side_updated && contact_side_updated, "training did not reach both signed facing inputs");
    require(next[focus_offset + width] != weights[focus_offset + width] &&
            next[focus_offset + (2 + HealthFraction) * (width + 1) + width] !=
                weights[focus_offset + (2 + HealthFraction) * (width + 1) + width],
            "combat replay did not train the keep and shared hostile scores");
    const auto sample = batch->front().back().observation;
    input.observation = sample;
    const auto before = infer(weights, input);
    std::swap_ranges(input.observation.begin() + contact_offset(0),
                     input.observation.begin() + contact_offset(1), input.observation.begin() + contact_offset(3));
    for (auto first : {PositiveEffects, NegativeEffects, SensePositiveEffects, SenseNegativeEffects})
        std::swap_ranges(input.observation.begin() + first, input.observation.begin() + first + EffectFeatures,
                         input.observation.begin() + first + EffectFeatures);
    const auto reordered = infer(weights, input);
    for (unsigned i = 0; i < actions; ++i)
        require(std::abs(before.scores[i] - reordered.scores[i]) < 1e-6f, "contact or effect ordering changed the policy");
    require(std::abs(before.sense_scores[1] - reordered.sense_scores[4]) < 1e-6f &&
            std::abs(before.sense_scores[4] - reordered.sense_scores[1]) < 1e-6f,
            "request scores should follow the contact when its observation row moves");
}

void focus_scoring() {
    Weights weights{};
    weights[focus_offset + width] = .1f;
    weights[focus_offset + (2 + Present) * (width + 1) + width] = .6f;
    weights[focus_offset + (2 + HealthFraction) * (width + 1) + width] = -.5f;
    NetworkInput input;
    input.focus_mask = 1U | (1U << 1) | (1U << 4);
    const auto first = contact_offset(focus_contact(1)), fourth = contact_offset(focus_contact(4));
    input.observation[first + Present] = input.observation[fourth + Present] = 1.f;
    input.observation[first + HealthFraction] = .8f;
    input.observation[fourth + HealthFraction] = .2f;
    const auto before = infer(weights, input);
    require(best_focus(before, input.focus_mask) == 4, "the shared scorer did not prefer a wounded eligible contact");
    std::swap_ranges(input.observation.begin() + first, input.observation.begin() + first + contact_features,
                     input.observation.begin() + fourth);
    const auto reordered = infer(weights, input);
    require(best_focus(reordered, input.focus_mask) == 1 && before.focus_scores[4] == reordered.focus_scores[1] &&
            before.focus_scores[1] == reordered.focus_scores[4], "the focus scorer learned a contact slot preference");
    require(best_focus(reordered, 1U) == 0 && best_focus(reordered, 0U) == focus_actions,
            "an ineligible target passed the focus mask");
    require(best_focus(infer(initial_weights(729), input), input.focus_mask) == 0,
            "fresh focus weights did not prefer keeping the current target");
}

void retained_observation() {
    Weights weights{};
    weights[SenseHere] = 1.f;
    weights[encoded_features] = -.5f;
    for (unsigned branch = 0; branch < 2; ++branch) {
        const unsigned chunk = extra_lstm_offset + branch * extra_lstm_parameters;
        constexpr unsigned inputs = width + extra_width, stride = inputs + 1;
        weights[chunk + inputs] = 3.f;
        weights[chunk + extra_width * stride + inputs] = 3.5f;
        weights[chunk + 2 * extra_width * stride] = 4.f;
        weights[chunk + 3 * extra_width * stride + inputs] = 3.f;
        weights[decide_offset + width + branch * extra_width] = 1.f;
    }
    weights[output_offset + width] = .15f;
    weights[output_offset + width + 1] = 1.f;

    NetworkInput covered, exposed;
    covered.observation[SenseHere] = .75f;
    exposed.observation[SenseHere] = .25f;
    covered.memory = infer(weights, covered).memory;
    exposed.memory = infer(weights, exposed).memory;
    covered.observation = exposed.observation = {};
    for (int i = 0; i < 20; ++i) {
        covered.memory = infer(weights, covered).memory;
        exposed.memory = infer(weights, exposed).memory;
    }
    require(best_action(infer(weights, covered), 3) == 1 && best_action(infer(weights, exposed), 3) == 0,
            "an earlier cover reply could not influence a later decision with identical current observations");
}

constexpr std::uint64_t legacy_trained = 0b1010101;

template <unsigned revision, unsigned old_scalars, unsigned old_contact_features, unsigned old_parameters>
std::uint64_t legacy_checkpoint_fixture(const Profiles &profiles, const fs::path &file) {
    constexpr std::uint64_t version = 0x4357414900000000ULL | revision;
    auto legacy = std::make_unique<std::array<std::array<float, old_parameters>, classes>>();
    auto expected = std::make_unique<Models>();
    constexpr unsigned old_effect_groups = revision >= 7 ? effect_groups : revision == 6 ? 2 : 0;
    for (unsigned model = 0; model < classes; ++model) {
        auto &weights = (*expected)[model];
        weights = initial_weights(12371U + model * 983U);
        unsigned kept = 0;
        const auto keep = [&](unsigned index) {
            weights[index] += .006f;
            (*legacy)[model].at(kept++) = weights[index];
        };
        for (unsigned row = 0; row < width; ++row) {
            const unsigned base = row * (encoded_features + 1);
            for (unsigned i = 0; i < encoded_features; ++i) {
                if ((revision >= 13 && i < full_encoded_features - (15 - std::min(revision, 15U))) || i < old_scalars || (i >= scalar_features &&
                    i < scalar_features + 2 * contact_width + old_effect_groups * effect_width))
                    keep(base + i);
                else if (i < RuneHoldRemaining || i >= TargetYawError)
                    weights[base + i] = 0.f;
            }
            keep(base + encoded_features);
            weights[base + TargetYawError] = weights[base + AimYawError] = 0.f;
        }
        if constexpr (revision >= 7) {
            for (unsigned i = lstm_offset; i < contact_encoder_offset; ++i)
                keep(i);
            for (unsigned row = 0; row < contact_width; ++row) {
                const unsigned base = contact_encoder_offset + row * (contact_features + 1);
                for (unsigned i = 0; i < old_contact_features; ++i)
                    keep(base + i);
                std::fill(weights.begin() + base + old_contact_features, weights.begin() + base + contact_features, 0.f);
                keep(base + contact_features);
            }
            constexpr auto old_focus_end = focus_offset + (2 + old_contact_features) * (width + 1);
            for (unsigned i = effect_encoder_offset; i < (revision >= 9 ? old_focus_end : focus_offset); ++i)
                keep(i);
            std::fill(weights.begin() + old_focus_end, weights.begin() + aim_offset, 0.f);
            if constexpr (revision >= 11)
                for (unsigned i = aim_offset; i < compact_layout.base_parameters; ++i)
                    keep(i);
            if constexpr (revision >= 11)
                for (unsigned row = 0; row < aim_choices; ++row)
                    weights[aim_offset + row * aim_row_size + width + 1] = 0.f;
            if constexpr (revision == 10)
                for (unsigned i = 0; i <= width; ++i)
                    (*legacy)[model].at(kept++) = .012f + .003f * i;
        } else {
            for (unsigned i = lstm_offset; i < extra_lstm_offset; ++i)
                keep(i);
            for (unsigned row = 0; row < width; ++row) {
                const unsigned base = decide_offset + row * (memory_width + 1);
                for (unsigned i = 0; i < width; ++i)
                    keep(base + i);
                std::fill(weights.begin() + base + width, weights.begin() + base + memory_width, 0.f);
                keep(base + memory_width);
            }
            for (unsigned i = output_offset; i < contact_encoder_offset; ++i)
                keep(i);
            for (unsigned row = 0; row < contact_width; ++row) {
                const unsigned base = contact_encoder_offset + row * (contact_features + 1);
                for (unsigned i = 0; i < old_contact_features; ++i)
                    keep(base + i);
                std::fill(weights.begin() + base + old_contact_features, weights.begin() + base + contact_features, 0.f);
                keep(base + contact_features);
            }
            if constexpr (revision == 6)
                for (unsigned i = effect_encoder_offset; i < sense_offset; ++i)
                    keep(i);
        }
        require(kept == old_parameters, "invalid legacy checkpoint fixture size");
    }
    auto compatibility = version;
    for (const auto &profile : profiles) {
        compatibility = hash_bytes(std::as_bytes(std::span(profile.base)), compatibility);
        compatibility = hash_bytes(std::as_bytes(std::span(profile.intents).first(profile.count)), compatibility);
    }
    const std::array header{version, compatibility, hash_bytes(std::as_bytes(std::span(*legacy)), legacy_trained),
                            legacy_trained};
    fs::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary);
    stream.write(reinterpret_cast<const char *>(header.data()), sizeof(header));
    stream.write(reinterpret_cast<const char *>(legacy->data()), sizeof(*legacy));
    stream.close();
    require(bool(stream), "could not write the legacy checkpoint fixture");
    return hash_bytes(std::as_bytes(std::span(*expected)));
}

void replay_lifecycle(const Profiles &profiles, const fs::path &directory) {
    const auto file = directory / checkpoint_filename;
    const auto legacy = directory / "classes-v4.bin";
    const auto v5 = directory / "classes-v5.bin";
    const auto v6 = directory / "classes-v6.bin";
    const auto v7 = directory / "classes-v7.bin";
    const auto v8 = directory / "classes-v8.bin";
    const auto v9 = directory / "classes-v9.bin";
    const auto v10 = directory / "classes-v10.bin";
    const auto v11 = directory / "classes-v11.bin";
    const auto v12 = directory / "classes-v12.bin";
    const auto v13 = directory / "classes-v13.bin";
    const auto v14 = directory / "classes-v14.bin";
    const auto v15 = directory / "classes-v15.bin";
    const auto v16 = directory / "classes-v16.bin";
    const auto digest = legacy_checkpoint_fixture<4, 132, 60, 15688>(profiles, legacy);
    const auto old_time = fs::last_write_time(legacy);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v4" && migrated.digest() == digest &&
                migrated.save() && !fs::exists(file), "v4 migration did not preserve weights and zero the new inputs");
    }
    const auto v5_digest = legacy_checkpoint_fixture<5, 133, 61, 15728>(profiles, v5);
    const auto v5_time = fs::last_write_time(v5);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v5" && migrated.digest() == v5_digest &&
                migrated.save() && !fs::exists(file), "v5 migration did not preserve weights and zero the new inputs");
    }
    const auto v6_digest = legacy_checkpoint_fixture<6, 155, 61, 16858>(profiles, v6);
    const auto v6_time = fs::last_write_time(v6);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v6" && migrated.digest() == v6_digest &&
                migrated.save() && !fs::exists(file), "v6 migration did not preserve previous combat behavior");
    }
    const auto v7_digest = legacy_checkpoint_fixture<7, 174, 62, 25913>(profiles, v7);
    const auto v7_time = fs::last_write_time(v7);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v7" && migrated.digest() == v7_digest &&
                migrated.save() && !fs::exists(file), "v7 migration did not retain old weights and initialize inputs");
    }
    const auto v8_digest = legacy_checkpoint_fixture<8, TargetYawError, ContactCombat, 27865>(profiles, v8);
    const auto v8_time = fs::last_write_time(v8);
    {
        Learner explicit_v8(profiles, v8);
        require(explicit_v8.checkpoint_status() == "Checkpoint loaded from v8" && explicit_v8.digest() == v8_digest &&
                explicit_v8.save() && fs::last_write_time(v8) == v8_time, "an explicit v8 checkpoint did not migrate");
    }
    const auto v9_digest = legacy_checkpoint_fixture<9, TargetYawError, ContactCombat, 29977>(profiles, v9);
    const auto v9_time = fs::last_write_time(v9);
    {
        Learner explicit_v9(profiles, v9);
        require(explicit_v9.checkpoint_status() == "Checkpoint loaded from v9" && explicit_v9.digest() == v9_digest &&
                explicit_v9.save() && fs::last_write_time(v9) == v9_time, "an explicit v9 checkpoint did not migrate");
    }
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v9" && migrated.digest() == v9_digest &&
                migrated.save() && !fs::exists(file), "v9 migration did not preserve prior weights or initialize aim");
    }
    const auto v10_digest = legacy_checkpoint_fixture<10, scalar_features, ContactCombat, 30074>(profiles, v10);
    const auto v10_time = fs::last_write_time(v10);
    {
        Learner explicit_v10(profiles, v10);
        require(explicit_v10.checkpoint_status() == "Checkpoint loaded from v10" && explicit_v10.digest() == v10_digest &&
                explicit_v10.save() && fs::last_write_time(v10) == v10_time, "an explicit v10 checkpoint did not migrate");
    }
    const auto v11_digest = legacy_checkpoint_fixture<11, scalar_features, ContactCombat, 30356>(profiles, v11);
    const auto v11_time = fs::last_write_time(v11);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v11" && migrated.digest() == v11_digest &&
                migrated.save() && !fs::exists(file), "v11 migration changed the existing network weights");
    }
    const auto v12_digest = legacy_checkpoint_fixture<12, scalar_features, ContactCombat, 30356>(profiles, v12);
    const auto v12_time = fs::last_write_time(v12);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v12" && migrated.digest() == v12_digest &&
                migrated.save() && !fs::exists(file), "v12 migration changed existing weights or left new input weights active");
    }
    auto sidecar = v11;
    sidecar.replace_extension(".v12.bin");
    fs::copy_file(v12, sidecar);
    {
        Learner migrated(profiles, v11);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v12" && migrated.digest() == v12_digest,
                "checkpoint migration missed the newer sidecar from an explicitly selected checkpoint");
    }
    fs::remove(sidecar);
    const auto v13_digest = legacy_checkpoint_fixture<13, scalar_features, ContactCombat, 30868>(profiles, v13);
    const auto v13_time = fs::last_write_time(v13);
    const auto bank = std::make_unique<ModelWeights>(combat_model(WeightSet::Standard));
    const auto legacy_record = read_model_checkpoint(v13, profiles, WeightSet::Standard, *bank);
    require(legacy_record && legacy_record->progress.trained == legacy_trained &&
            legacy_record->progress.updates == decltype(Stats::updates){},
            "a legacy training mask was interpreted as update counts");
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v13" && migrated.digest() == v13_digest &&
                migrated.save() && !fs::exists(file), "v13 migration changed existing weights or activated new columns");
    }
    const auto v14_digest = legacy_checkpoint_fixture<14, scalar_features, ContactCombat, 30900>(profiles, v14);
    const auto v14_time = fs::last_write_time(v14);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v14" && migrated.digest() == v14_digest &&
                migrated.save() && !fs::exists(file), "v14 migration changed existing weights or activated new inputs");
    }
    const auto v15_digest = legacy_checkpoint_fixture<15, scalar_features, ContactCombat, 30932>(profiles, v15);
    const auto v15_time = fs::last_write_time(v15);
    {
        Learner migrated(profiles, file);
        require(migrated.checkpoint_status() == "Checkpoint loaded from v15" && migrated.digest() == v15_digest &&
                migrated.save() && !fs::exists(file), "v15 migration changed existing weights or activated the contact combat input");
    }
    const auto v16_digest = legacy_checkpoint_fixture<16, scalar_features, legacy_contact_features, 30973>(profiles, v16);
    const auto v16_time = fs::last_write_time(v16);
    Learner learner(profiles, file);
    require(learner.checkpoint_status() == "Checkpoint loaded from v16" && learner.digest() == v16_digest &&
            learner.save() && !fs::exists(file), "v16 migration changed existing weights or activated new perception heads");
    learner.mode(Mode::Learn);
    Sample sample;
    sample.actor = 42;
    sample.engaged = true;
    sample.input.observation[0] = .75f;
    sample.input.observation[LifeSeed] = -.625f;
    sample.input.observation[OwnCombat] = .35f;
    sample.mask = 1;
    Credit late, retained;
    const auto original = learner.digest();
    for (unsigned tick = 1; tick <= 100; ++tick) {
        if (tick % 3 == 1) {
            learner.tick(tick, std::span(&sample, 1));
            const auto *choice = learner.choice(sample.actor, tick);
            require(choice && choice->credit && choice->intent == Intent::Route, "invalid replay action");
            learner.reward(choice->credit, .3f);
            late = choice->credit;
            if (tick == 1)
                retained = learner.retain_objective_credit(late);
            if (tick % 15 == 13) {
                learner.interrupt(sample.actor, true);
                require(!learner.last_choice(sample.actor), "dead actor retained its decision");
                learner.reward(late, .7f);
                ++sample.actor;
            }
        } else
            learner.tick(tick, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    learner.reward_objective(retained, .7f);
    require(retained.rotation() && learner.stats().objective_rewards == 1,
            "objective credit did not survive the interrupted decision chain");
    learner.end_world();
    require(learner.stats().deaths && learner.stats().delayed_rewards && learner.stats().cpu_updates &&
            learner.digest() != original && learner.save(), "death, late credit, CPU training, or persistence failed");
    Learner frozen(profiles, file);
    require(frozen.digest() == learner.digest() && frozen.checkpoint_status() == "Checkpoint loaded",
            "checkpoint failed to restore across sessions");
    frozen.mode(Mode::Frozen);
    frozen.tick(1, std::span(&sample, 1));
    frozen.reward(late, 1.f);
    frozen.tick(2, {});
    require(frozen.stats().cpu_updates == 0 && frozen.digest() == learner.digest(), "frozen inference modified weights");
    const auto first_record = read_model_checkpoint(file, profiles, WeightSet::Standard, *bank);
    require(first_record && first_record->progress.updates == learner.stats().updates,
            "checkpoint missed accepted per-class updates");
    {
        Learner resumed(profiles, file, {}, {.trial = TrainingTrial::Baseline});
        resumed.mode(Mode::Learn);
        sample.input.model = 1;
        for (unsigned tick = 1; tick <= 73; ++tick)
            resumed.tick(tick, tick % 3 == 1 ? std::span(&sample, 1) : std::span<Sample>{});
        require(resumed.stats().updates[1] > 0 && resumed.save(), "second class did not train after reload");
        auto expected = first_record->progress.updates;
        expected[1] += resumed.stats().updates[1];
        const auto record = read_model_checkpoint(file, profiles, WeightSet::Standard, *bank);
        require(record && record->progress.updates == expected,
                "resumed learning reset or spread class update counts");
    }
    std::ifstream saved(file, std::ios::binary);
    std::array<std::uint64_t, 4> header{};
    require(bool(saved.read(reinterpret_cast<char *>(header.data()), sizeof(header))) &&
            header[0] == combat_model(WeightSet::Standard).version &&
            (header[3] & legacy_trained) == legacy_trained &&
            fs::last_write_time(legacy) == old_time && fs::last_write_time(v5) == v5_time &&
            fs::last_write_time(v6) == v6_time && fs::last_write_time(v7) == v7_time,
            "v16 save dropped training metadata or touched a legacy file");
    saved.close();
    std::fstream(file, std::ios::binary | std::ios::in | std::ios::out)
        .seekp(sizeof(header)).put(static_cast<char>(first_record->progress.updates[0] ^ 1));
    require(!read_model_checkpoint(file, profiles, WeightSet::Standard, *bank), "damaged update counts were accepted");
    std::ofstream(file, std::ios::binary | std::ios::trunc) << "broken";
    Learner rejected(profiles, file);
    Learner fresh(profiles, {});
    require(rejected.digest() == fresh.digest() && rejected.checkpoint_status().starts_with("Checkpoint rejected"),
            "corrupt checkpoint was accepted");
    fs::remove(file);
    fs::remove(legacy);
    fs::remove(v5);
    fs::remove(v6);
    fs::remove(v7);
    require(fs::last_write_time(v8) == v8_time && fs::last_write_time(v9) == v9_time &&
            fs::last_write_time(v10) == v10_time && fs::last_write_time(v11) == v11_time &&
            fs::last_write_time(v12) == v12_time && fs::last_write_time(v13) == v13_time &&
            fs::last_write_time(v14) == v14_time && fs::last_write_time(v15) == v15_time && fs::last_write_time(v16) == v16_time,
            "the migrated learner overwrote an older checkpoint");
    fs::remove(v8);
    fs::remove(v9);
    fs::remove(v10);
    fs::remove(v11);
    fs::remove(v12);
    fs::remove(v13);
    fs::remove(v14);
    fs::remove(v15);
    fs::remove(v16);
    fs::remove(directory);
}

class ForcedActions : public Compute {
  public:
    unsigned action = 1;
    unsigned aim = hold_aim;
    unsigned sense_request = sense_actions;
    unsigned focus = focus_actions;
    unsigned batches = 0;
    bool busy = false;
    std::vector<NetworkInput> inputs;
    bool submit_inference(std::span<const ModelBank>, std::span<const NetworkInput> batch) override {
        ++batches;
        inputs.assign(batch.begin(), batch.end());
        queued_sense_ = sense_request;
        queued_focus_ = focus;
        return true;
    }
    Poll read_inference(std::span<NetworkOutput> output) override {
        if (busy)
            return Poll::Busy;
        for (auto &row : output) {
            row = {};
            row.scores[action] = 1;
            if (aim > hold_aim && aim < score_count)
                row.scores[aim] = 1;
            if (queued_sense_ < sense_actions)
                row.sense_scores[queued_sense_] = 1;
            if (queued_focus_ < focus_actions)
                row.focus_scores[queued_focus_] = 1;
        }
        return Poll::Ready;
    }
    bool submit_training(const Weights &, const Weights &, std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    std::string_view device() const override { return "Fixture"; }

  private:
    unsigned queued_sense_ = sense_actions;
    unsigned queued_focus_ = focus_actions;
};

unsigned action_for(const Profile &profile, Intent intent) {
    if (intent == Intent::Mount)
        return mount_action;
    const auto it = std::find(profile.intents.begin(), profile.intents.begin() + profile.count, intent);
    require(it != profile.intents.begin() + profile.count, "fixture intent missing from class profile");
    return static_cast<unsigned>(it - profile.intents.begin());
}

void aim_rate_competition() {
    constexpr double period = decision_ticks * limits::step;
    const auto scores = [](double yaw, double pitch) {
        return geometric_aim_scores(static_cast<float>(yaw / std::numbers::pi), static_cast<float>(pitch / std::numbers::pi));
    };
    const unsigned all = (1u << aim_choices) - 1;
    const auto far = scores(2.9, .3);
    const auto coarse = select_aim_rate(far, far, all, period, actor_turn_speed);
    require(coarse.score == aim_score(Intent::AimRight) && std::abs(std::abs(coarse.rate) - actor_turn_speed) < 1e-9 &&
                coarse.rate.real() > 0. && coarse.rate.imag() > 0.,
            "rear aim did not request a simultaneous native-speed turn");
    const auto near = scores(-.015, -.008);
    const auto fine = select_aim_rate(near, near, all, period, actor_turn_speed);
    require(fine.score == aim_score(Intent::FineLeft) && std::abs(fine.rate.real() * period + .015) < 1e-7 &&
                std::abs(fine.rate.imag() * period + .008) < 1e-7,
            "near aim did not choose a fine turn that closes both axes");
    const auto lock = scores(.0015, -.0015);
    const auto hold = select_aim_rate(lock, lock, all, period, actor_turn_speed);
    require(hold.score == hold_aim && hold.rate == AimVector{}, "aim inside the lock radius did not hold steady");
    const auto outside = scores(.0028, .0028);
    require(select_aim_rate(outside, outside, all, period, actor_turn_speed).score != hold_aim,
            "lock ignored the combined magnitude of two small errors");
    const unsigned yaw_only = (1u << (aim_score(Intent::AimRight) - hold_aim));
    const auto restricted = select_aim_rate(far, far, yaw_only, period, actor_turn_speed);
    require(restricted.rate.real() > 0. && restricted.rate.imag() == 0., "turn rate bypassed the native aim mask");
    const auto lower = scores(-.009, -.008);
    const auto adjusted = select_aim_rate(near, lower, all, period, actor_turn_speed);
    require(adjusted.rate.real() > fine.rate.real() && adjusted.rate.imag() < 0.,
            "competitive signed scores did not change the fine turn rate");

    const AimVector measured{.0028, -.0028};
    ComplexAimOutput steering{};
    steering[CoarseSensitivity] = {.8, .8};
    steering[FineSensitivity] = {.155, .155};
    steering[PositiveDirection] = {.7, .2};
    steering[NegativeDirection] = {.2, .7};
    steering[AimLock] = std::polar(1., measured.real());
    steering[PitchLock] = {measured.imag() / fine_aim_step, 0};
    const auto diagonal = select_complex_aim_rate(steering, measured, all, period, shield_turn_speed);
    require(diagonal.score >= hold_aim + 5 && diagonal.rate.real() > 0. && diagonal.rate.imag() < 0.,
            "Both components of the lock and directional outputs must drive fine steering");
    steering[AimLock] = std::polar(1., .0015);
    steering[PitchLock] = {-.0015 / fine_aim_step, 0};
    require(select_complex_aim_rate(steering, measured, all, period, shield_turn_speed).rate == AimVector{},
            "Complex lock magnitude did not hold aim inside the tolerance");
    steering[AimLock] = std::polar(1., 2.);
    steering[PitchLock] = {-1. / fine_aim_step, 0};
    const auto masked = select_complex_aim_rate(steering, {2., -1.}, yaw_only, period, shield_turn_speed);
    require(masked.rate.real() > 0. && masked.rate.real() <= shield_turn_speed && masked.rate.imag() == 0.,
            "Complex steering bypassed the mask or the shield turn-rate limit");
}

void accuracy_cell(const fs::path &root, const Profiles &profiles) {
    const auto assets = root / "assets";
    auto catalog = load_catalog(assets, {}, assets / "testingroom");
    author_combat_drill(catalog);
    const CombatDrillOptions options{.classes = {"core:archer"}, .copies = 1, .setup = DrillSetup::Behind};
    auto recipe = combat_drill_recipe(catalog.factions.size(), options);
    const double radius = recipe.curvature_radius;
    const Terrain terrain(std::move(recipe), options.seed, radius);
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    backend->action = 0;
    Learner learner(profiles, {}, std::move(backend), {.aim_objective = AimObjective::Combat});
    learner.mode(Mode::Learn);
    World world(catalog, terrain, false, 16, std::span<const PropPlacement>{}, false);
    world.attach_combat_ai(&learner);
    world.start_combat_drill(options);
    const auto &cell = *world.combat_drill();
    const auto &lane = cell.lanes().front();
    constexpr unsigned ticks_per_round = 8 * 30;
    for (unsigned tick = 0; tick <= ticks_per_round; ++tick)
        world.step();
    require(cell.round() == 2 && lane.projectile_accuracy == .5f, "guided shots changed the independent accuracy estimate");
    unsigned model = 0;
    const auto *profile = learner.profile(lane.base, model);
    require(profile, "missing archer practice profile");
    const auto initial_misses = world.stats().projectile_arrows_missed;
    const auto initial_shots = lane.score().resolved_projectiles;
    for (unsigned tick = 1; tick < ticks_per_round; ++tick) {
        const auto phase = world.inspect(lane.trainee)->weapon.phase;
        scripted->action = action_for(*profile, phase == WeaponPhase::Draw ? Intent::Release : Intent::Primary);
        world.step();
        const auto misses = world.stats().projectile_arrows_missed - initial_misses;
        require(lane.score().resolved_projectiles - initial_shots == misses && lane.score().projectile_hits == 0,
                "practice accuracy did not count each resolved miss exactly once");
        require(std::abs(lane.projectile_accuracy - .5 * std::pow(.9, static_cast<double>(misses))) < 1e-6,
                "practice accuracy did not respond smoothly to the resolved misses");
    }
    require(world.stats().projectile_arrows_missed - initial_misses >= 5, "rear fixture did not sustain a miss streak");
}

void class_abilities_cell(const fs::path &root, const Profiles &profiles) {
    const auto assets = root / "assets";
    auto catalog = load_catalog(assets, {}, assets / "testingroom");
    author_combat_drill(catalog);
    const CombatDrillOptions options{.classes = {"core:arcanist", "core:cleric"}, .copies = 1,
                                     .distractions = DrillDistractions::ClassAbilities};
    auto recipe = combat_drill_recipe(catalog.factions.size(), options);
    const double radius = recipe.curvature_radius;
    const Terrain terrain(std::move(recipe), options.seed, radius);
    auto backend = std::make_unique<ForcedActions>();
    backend->action = ability_action(0);
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 16, std::span<const PropPlacement>{}, false);
    world.attach_combat_ai(&learner);
    world.start_combat_drill(options);
    const auto &cell = *world.combat_drill();
    const auto &arcanist = cell.lanes().front();
    const auto &cleric = cell.lanes().back();
    require(cell.full_combat() && !cell.demonstrating() && arcanist.ability.definition && cleric.ability.definition &&
                arcanist.ability.definition->kind == AbilityKind::FrostNova && cleric.ability.definition->kind == AbilityKind::Renew &&
                world.inspect(cleric.ability.patient), "ability practice did not stage independent proximity and ally scenarios");
    const double mana = world.inspect(arcanist.trainee)->values.mana();
    require(arcanist.abilities[0].rounds == 1 && !arcanist.abilities[0].casts && !arcanist.abilities[0].outcomes,
            "starting ability practice credited an ability before the learner acted");
    for (unsigned tick = 0; tick < 24; ++tick)
        world.step();
    const auto &score = arcanist.abilities[0];
    const auto *enemy = world.inspect(arcanist.target);
    require(score.opportunities > 0 && score.choices == 1 && score.casts == 1 && score.outcomes == 1 && enemy &&
                world.inspect(arcanist.trainee)->values.mana() < mana &&
                std::ranges::any_of(enemy->debuffs, [&](const auto &effect) {
                    return effect.id == frost_nova_effect && effect.source == arcanist.trainee.ref;
                }), "ability practice did not record the learner's native resource spend and root");
}

void death_learning(const fs::path &root, const Profiles &profiles) {
    class CaptureReplay final : public ForcedActions {
      public:
        std::vector<Sequence> batch;
        bool submit_training(const Weights &online, const Weights &, std::span<const Sequence> samples) override {
            batch.assign(samples.begin(), samples.end());
            weights_ = online;
            return true;
        }
        Poll read_training(Weights &weights) override {
            weights = weights_;
            return Poll::Ready;
        }

      private:
        Weights weights_;
    };

    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    auto backend = std::make_unique<CaptureReplay>();
    auto *replay = backend.get();
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Learn);
    World world(catalog, terrain, false, 20, std::span<const PropPlacement>{}, false);
    FactionModes modes;
    modes.fill(Mode::Learn);
    modes[1] = Mode::Frozen;
    world.attach_combat_ai(&learner, modes);
    require(world.set_relation(0, 1, -1, true), "could not stage hostile damage");

    constexpr unsigned ordinary_deaths = 6;
    constexpr std::array seated{PostActivity::Sit, PostActivity::Eat, PostActivity::Drink};
    constexpr unsigned combat_deaths = ordinary_deaths + static_cast<unsigned>(seated.size());
    constexpr unsigned default_punished = combat_deaths, custom_punished = combat_deaths + 1,
                       frozen_killed = combat_deaths + 2, administrative = combat_deaths + 3;
    std::array<Handle, 15> bodies;
    std::vector<Sample> samples(bodies.size());
    unsigned model = 0;
    require(learner.profile("core:swordsman", model) != nullptr, "missing swordsman combat profile");
    for (unsigned i = 0; i < bodies.size(); ++i) {
        const auto point = terrain.surface(terrain.space().from_fermi(5. * (i % 4), 5. * (i / 4)));
        const int faction = i == frozen_killed ? 1 : 0;
        bodies[i] = world.spawn("core:swordsman", faction, point, 0.);
        const auto *actor = world.inspect(bodies[i]);
        require(actor && actor->controller == Controller::SquadAI, "could not stage a learning victim");
        if (i >= ordinary_deaths && i < combat_deaths)
            const_cast<Actor &>(*actor).activity = BuildingUse{{actor->position, actor->yaw, seated[i - ordinary_deaths]}};
        samples[i].actor = bodies[i].ref;
        samples[i].faction = faction;
        samples[i].input.model = model;
        samples[i].input.observation[Health] = .25f;
    }
    learner.tick(3, samples);
    learner.tick(4, {});
    for (unsigned i = 0; i < samples.size(); ++i) {
        const auto *choice = learner.last_choice(bodies[i].ref);
        if (i == frozen_killed) {
            require(choice && !choice->credit, "frozen victim gained learning credit");
            continue;
        }
        require(choice && choice->credit, "victim has no decision history");
        learner.reward(choice->credit, .2f);
        samples[i].input.observation[Health] = i < ordinary_deaths ? .75f : .5f;
    }
    samples[default_punished].input.observation[Health] = .62f;
    samples[custom_punished].input.observation[Health] = .65f;
    learner.tick(6, samples);
    learner.tick(7, {});

    for (unsigned i = 0; i < combat_deaths; ++i)
        require(world.damage_actor(bodies[i], world.inspect(bodies[i])->values.health(), 1), "fatal hit failed");
    require(world.punish(bodies[default_punished], 2 * death_penalty) == World::PunishResult::Penalized &&
            world.punish(bodies[custom_punished], .9f) == World::PunishResult::Penalized,
            "punishment failed to close the selected learning decisions");
    require(world.punish(bodies[frozen_killed], 2 * death_penalty) == World::PunishResult::Killed,
            "punishing a frozen actor should be a plain administrative kill");
    require(world.kill(bodies[administrative]), "administrative kill failed");
    require(world.kill_all() == bodies.size() - administrative - 1, "administrative killall missed victims");
    require(world.factions()[0].losses == bodies.size() - 1 && world.factions()[1].losses == 1 &&
            world.factions()[1].kills == combat_deaths,
            "learning exemptions changed simulation casualties");
    require(learner.stats().deaths == ordinary_deaths + 2, "an exempt death was charged or a terminal penalty was skipped");
    for (auto body : bodies)
        require(!world.inspect(body) && !learner.last_choice(body.ref), "dead victim retained an active decision");

    bool saw_combat_death = false, saw_previous_decision = false, saw_default = false, saw_custom = false;
    for (unsigned tick = 14; tick <= 56; tick += 6) {
        replay->batch.clear();
        learner.tick(tick, {});
        for (const auto &sequence : replay->batch) {
            const auto &last = sequence[sequence_steps - 2];
            require(last.observation[Health] != .5f, "exempt death became a replay target");
            if (last.observation[Health] == .75f) {
                saw_combat_death = true;
                require(last.discount == 0 && std::abs(last.reward + 1.4f) < 1e-5f, "ordinary death lost its penalties");
            } else if (last.observation[Health] == .62f || last.observation[Health] == .65f) {
                const bool standard = last.observation[Health] == .62f;
                require(last.discount == 0 && std::abs(last.reward + (standard ? 2 * death_penalty : .9f)) < 1e-5f,
                        "manual penalty was combined with ordinary damage or death credit");
                saw_default |= standard;
                saw_custom |= !standard;
            } else {
                require(last.observation[Health] == .25f && last.discount == .97f && std::abs(last.reward - .2f) < 1e-5f,
                        "death changed the reward or successor for an earlier decision");
                saw_previous_decision |= sequence.back().observation[Health] == .5f;
            }
        }
    }
    require(saw_combat_death && saw_previous_decision && saw_default && saw_custom,
            "replay omitted a combat death, a punishment or the history before an exempt death");
}

void learned_target_focus(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto point = [&](double x, double z) { return terrain.surface(terrain.space().from_fermi(x, z)); };
    const VisualRecipe wall{"test:focus_wall", {{.primitive = Primitive::Box, .center = {0, 1.6f, 0},
                                                .size = {1.8f, 3.2f, .5f}, .solid = true}}};
    catalog.visuals.emplace(wall.id, wall);
    const std::array props{PropPlacement{wall.id, "Focus sight wall", point(0, 3), 0, 1, -1, false}};
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    scripted->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 20, props, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:archer", 0, point(0, 0), 0.);
    const auto enemy_at = [&](double x, double z) {
        const auto position = point(x, z);
        const auto body = world.spawn("core:swordsman", 1, position, 0., ActorRole::Npc);
        require(body && world.set_ai(body, false) && world.teleport(body, position), "could not place a focus candidate");
        return body;
    };
    const auto first = enemy_at(0, 7);
    const auto gate = std::ranges::find(world.objects(), wall.id, &WorldObject::base);
    require(bot && gate != world.objects().end() && world.teleport(bot, point(0, 0)) &&
            world.set_tactical_order(bot, point(0, 0), 12., 18., true, TacticalOrder::Combat::Native, {}, true) &&
            world.set_relation(0, 1, -1, true),
            "could not stage the focus fixture");
    world.set_combat_objective(bot, {point(0, 0), CombatDuty::Hold, true});
    world.attach_combat_ai(&learner);
    learner.inspect_actor(bot.ref);
    const auto next = [&](auto accept, const char *failure) -> DecisionTrace {
        const auto previous = learner.inspection() ? learner.inspection()->tick : 0;
        for (unsigned i = 0; i < 2 * sight_refresh_ticks; ++i) {
            world.step();
            if (const auto *trace = learner.inspection(); trace && trace->tick > previous && accept(*trace))
                return *trace;
        }
        throw std::runtime_error(failure);
    };
    const auto option_of = [](const DecisionTrace &trace, Handle body) {
        for (unsigned option = 1; option < focus_actions; ++option)
            if (trace.contacts[focus_contact(option)] == body.ref)
                return option;
        return focus_actions;
    };
    next([&](const auto &trace) { return trace.current_target == first.ref && trace.next_target == first.ref; },
         "could not keep the initial target");
    const auto second = enemy_at(4, 9);
    const auto outside = enemy_at(-15, 5);
    const auto beyond_contact = enemy_at(19, 4);
    const auto available = next([&](const auto &trace) {
        return option_of(trace, second) < focus_actions && option_of(trace, outside) < focus_actions &&
               option_of(trace, beyond_contact) < focus_actions;
    }, "the additional focus contacts did not arrive");
    require(available.current_target == first.ref && (available.input.focus_mask & 1U) &&
            (available.input.focus_mask & (1U << option_of(available, second))) &&
            !(available.input.focus_mask & (1U << option_of(available, first))) &&
            (available.input.focus_mask & (1U << option_of(available, outside))) &&
            (available.input.focus_mask & (1U << option_of(available, beyond_contact))),
            "an old tactical contact threshold restricted the model's retained targets");

    unsigned model = 0;
    const auto *profile = learner.profile("core:archer", model);
    require(profile != nullptr, "missing archer focus profile");
    scripted->action = action_for(*profile, Intent::Primary);
    const auto drawing = next([&](const auto &) { return world.inspect(bot)->weapon.phase == WeaponPhase::Draw; },
                              "the archer did not begin drawing");
    scripted->action = 0;
    const auto old_slot = option_of(drawing, second);
    require(old_slot < focus_actions, "the alternate target was missing during the bow draw");
    scripted->focus = old_slot;
    const unsigned batch = scripted->batches;
    for (unsigned i = 0; i < decision_ticks && scripted->batches == batch; ++i)
        world.step();
    require(scripted->batches > batch && world.teleport(second, point(4, 2.5)),
            "could not reorder targets while inference was pending");
    world.step();
    const auto *selected = learner.inspection();
    require(selected && selected->current_target == first.ref && selected->next_target == second.ref &&
            selected->focus == scripted->focus && world.inspect(bot)->weapon.phase == WeaponPhase::Draw,
            "choosing a different target during wind-up lost its original actor ID or cancelled the draw");

    scripted->focus = 0;
    const auto kept = next([&](const auto &trace) { return trace.current_target == second.ref; },
                           "the archer lost its new target");
    const auto new_slot = option_of(kept, second);
    require(new_slot < focus_actions && new_slot == old_slot &&
            kept.input.observation[contact_offset(focus_contact(new_slot)) + CurrentTarget] &&
            kept.focus == 0 && kept.next_target == second.ref && world.inspect(bot)->weapon.phase == WeaponPhase::Draw,
            "Keep did not preserve the selected target in its stable row");

    scripted->focus = option_of(kept, first);
    require(scripted->focus < focus_actions, "the previous target was missing");
    next([&](const auto &trace) { return trace.next_target == first.ref; }, "unable to queue the first target");
    require(world.set_prop_enabled(gate->handle, true) &&
            !world.sees_actor(*world.inspect(bot), *world.inspect(first)), "the wall did not block the pending target");
    scripted->focus = 0;
    const auto rejected = next([](const auto &) { return true; }, "the archer stopped making focus decisions");
    require(rejected.current_target == second.ref && rejected.next_target == second.ref,
            "an occluded switch displaced the eligible current target");

    require(world.kill(second), "could not invalidate the current target");
    const auto recovered = next([&](const auto &trace) {
        return trace.current_target == outside.ref || trace.current_target == beyond_contact.ref;
    },
                                "the archer did not acquire the enemy across the scripted leash");
    const auto remembered = option_of(recovered, second);
    require(recovered.next_target == recovered.current_target &&
            (remembered == focus_actions || !(recovered.input.focus_mask & (1U << remembered))),
            "the policy kept a dead target available for focus");
}

void native_observation_values(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", {});
    catalog.units.at("core:cleric").staff_cast = false;
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double z) { return terrain.surface(space.from_fermi(0, z)); };
    auto backend = std::make_unique<ForcedActions>();
    auto *inputs = backend.get();
    inputs->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:arcanist", 0, point(0), 0.);
    const auto enemy = world.spawn("core:swordsman", 1, point(6), 0., ActorRole::Npc);
    const auto ally = world.spawn("core:cleric", 0, point(-6), 0., ActorRole::Npc);
    require(bot && enemy && ally && world.set_ai(ally, false) && world.set_ai(enemy, false) &&
            world.set_relation(0, 1, -1, true) &&
            world.set_tactical_order(bot, point(0), 0., 15., true), "could not stage native input fixture");
    world.set_combat_objective(bot, {point(0), CombatDuty::Hold, true});
    world.attach_combat_ai(&learner);

    constexpr auto hostile = contact_offset(contacts_per_side);
    for (unsigned i = 0; i <= sight_refresh_ticks &&
         (inputs->inputs.empty() || !inputs->inputs.front().observation[hostile + Visible]); ++i)
        world.step();
    require(!inputs->inputs.empty() && inputs->inputs.front().observation[hostile + Visible],
            "the fixture could not acquire its hostile contact");
    const auto &first = inputs->inputs.front().observation;
    const float first_seed = first[LifeSeed];
    const float first_idle = first[OwnCombat];
    require(first_idle <= 0.f && first_idle > -.2f, "a new bot's combat duration did not begin near zero");
    require(world.use_secondary(ally) && first[contact_offset(0) + Warder] && first[contact_offset(0) + Ranged],
            "the healer's Ward and Radiance bolt capabilities did not reach the model");

    const auto attack_reach = first[59];
    const auto enemy_health = first[hostile + HealthCapacity];
    const auto expiry = world.stats().ticks + 2 * decision_ticks;
    require(world.add_modifier(bot, {"fixture-reach", Value::RangeMultiplier, 0, .5, expiry}) &&
            world.add_modifier(enemy, {"fixture-health", Value::MaxHealth, 100, 1, expiry}),
            "could not apply temporary input modifiers");
    for (unsigned i = 0; i < decision_ticks; ++i)
        world.step();
    require(inputs->inputs.front().observation[59] < attack_reach &&
            inputs->inputs.front().observation[hostile + HealthCapacity] > enemy_health,
            "active modifiers did not reach the model");
    require(inputs->inputs.front().observation[OwnCombat] < first_idle,
            "the idle observation did not decrease with time near an enemy");
    for (unsigned i = 0; i < decision_ticks; ++i)
        world.step();
    require(inputs->inputs.front().observation[59] == attack_reach &&
            inputs->inputs.front().observation[hostile + HealthCapacity] == enemy_health,
            "the observation retained reach or capacity from a modifier that expired this tick");

    require(world.jump(enemy), "could not jump the observed contact");
    const auto batch = inputs->batches;
    float expected_up = 0;
    for (unsigned i = 0; i < decision_ticks && inputs->batches == batch; ++i) {
        const auto &self = *world.inspect(bot), &other = *world.inspect(enemy);
        const auto velocity = space.transport(other.position, self.position, other.velocity_tangent);
        expected_up = static_cast<float>(space.dot(velocity, space.frame(self.position, self.yaw).up) / 12.);
        world.step();
    }
    require(inputs->batches > batch && expected_up > .3f, "the fixture did not observe a rising contact");
    const auto &sample = inputs->inputs.front().observation;
    require(sample[hostile + Airborne] && std::abs(sample[hostile + VelocityUp] - expected_up) < 1e-5f,
            "the contact's vertical speed did not match native motion");
    require(std::abs(first_seed) <= 1.f && sample[LifeSeed] == first_seed,
            "the life seed was out of range or changed between decisions");
    const auto next_seed = [&] {
        const auto previous = inputs->batches;
        for (unsigned i = 0; i <= 2 * decision_ticks && inputs->batches == previous; ++i)
            world.step();
        require(inputs->batches > previous && inputs->inputs.size() == 1, "could not sample a bot's life seed");
        return inputs->inputs.front().observation[LifeSeed];
    };
    learner.mode(Mode::Learn);
    require(next_seed() == first_seed, "changing learning mode rerolled the life seed");
    learner.mode(Mode::Frozen);
    require(world.kill(bot), "could not retire the first bot");
    const auto replacement = world.spawn("core:arcanist", 0, point(0), 0.);
    require(replacement && world.set_tactical_order(replacement, point(0), 0., 15., true), "could not spawn a new life");
    world.set_combat_objective(replacement, {point(0), CombatDuty::Hold, true});
    const auto new_seed = next_seed();
    require(new_seed != first_seed && std::abs(new_seed) <= 1.f && next_seed() == new_seed,
            "the replacement did not receive its own stable life seed");
    require(world.damage_actor(ally, 1, 1), "could not flag the allied contact in combat");
    next_seed();
    const auto &allied_combat = inputs->inputs.front().observation;
    require(allied_combat[OwnCombat] <= 0.f && allied_combat[contact_offset(0) + ContactCombat] >= .1f,
            "the allied contact's combat interval did not reach the bot independently");
    require(world.damage_actor(replacement, 1, 1), "could not flag the replacement in combat");
    next_seed();
    const auto began = inputs->inputs.front().observation[OwnCombat];
    next_seed();
    const auto duration = inputs->inputs.front().observation[OwnCombat];
    require(began >= .1f && began < .2f && duration > began && duration < 1.f,
            "the native combat observation did not encode bounded elapsed time");
    for (unsigned tick = 0; tick < limits::combat_grace_ticks; ++tick)
        world.step();
    next_seed();
    const auto just_idle = inputs->inputs.front().observation[OwnCombat];
    next_seed();
    const auto longer_idle = inputs->inputs.front().observation[OwnCombat];
    require(just_idle <= 0.f && just_idle > -.15f && longer_idle < just_idle && longer_idle > -1.f,
            "the signed observation did not restart from zero and decrease after combat expiry");
}

void spherical_combat_observations(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    MapRecipe recipe;
    recipe.geometry = h3::Geometry::Spherical;
    recipe.closed_ground = true;
    recipe.relief = 0;
    recipe.generate_scenery = false;
    recipe.generated_homes = catalog.factions.size();
    constexpr unsigned hostile = contact_offset(contacts_per_side);
    for (const double radius : {minimum_closed_sphere_radius, 96.}) {
        recipe.curvature_radius = radius;
        const Terrain terrain(recipe, 16309, 48, 41);
        const auto &space = terrain.space();
        const double half_turn = std::numbers::pi * radius;
        const auto at = [&](double east, double north) { return terrain.surface(space.from_fermi(east, north)); };
        const std::array positions{
            std::pair{at(0, half_turn - 3), at(0, -half_turn + 3)}, // Longitude wrap.
            std::pair{at(0, half_turn * .5 - 3), at(0, half_turn * .5 + 3)}, // Spatial-index hemisphere boundary.
            std::pair{at(.12, half_turn - .12), at(.12, -half_turn + 4.8)}, // Far-pole frame switch.
            std::pair{at(half_turn * .5 - 3, 0), at(half_turn * .5 - 3, half_turn - .10)} // High latitude.
        };
        for (unsigned i = 0; i < positions.size(); ++i) {
            const auto [from, to] = positions[i];
            auto backend = std::make_unique<ForcedActions>();
            auto *inputs = backend.get();
            inputs->action = 0;
            Learner learner(profiles, {}, std::move(backend));
            learner.mode(Mode::Frozen);
            World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
            world.reinforce_rate = 0;
            const auto bot = world.spawn("core:archer", 0, from, .31);
            const auto target = world.spawn("core:swordsman", 1, to, 0., ActorRole::Npc);
            require(bot && target && world.teleport(bot, from) && world.teleport(target, to) &&
                    world.set_ai(target, false) && world.set_relation(0, 1, -1, true) &&
                    world.set_tactical_order(bot, from, 0., 16., true), "could not place the spherical combat pair");
            world.attach_combat_ai(&learner);

            const auto check_visible = [&]() {
                for (unsigned tick = 0; tick <= 2 * sight_refresh_ticks; ++tick) {
                    const auto &self = *world.inspect(bot), &contact = *world.inspect(target);
                    const auto frame = space.frame(self.position, self.yaw);
                    const auto relative = space.log(self.position, contact.position);
                    const auto velocity = space.transport(contact.position, self.position, contact.velocity_tangent);
                    const auto point = contact.position;
                    const auto batch = inputs->batches;
                    world.step();
                    if (batch == inputs->batches || !inputs->inputs.front().observation[hostile + Visible])
                        continue;
                    const auto &sample = inputs->inputs.front().observation;
                    require(std::ranges::all_of(sample, [](float value) { return std::isfinite(value); }),
                            "non-finite spherical combat input");
                    const double distance = space.norm(relative);
                    require(distance > 3 && distance < 8 && std::abs(sample[hostile + Range] * 60. - distance) < 1e-4,
                            "nearby spherical enemy did not have a physical range");
                    const std::array axes{frame.east, frame.up, frame.north};
                    for (unsigned axis = 0; axis < axes.size(); ++axis) {
                        require(std::abs(sample[hostile + Right + axis] * 45. - space.dot(relative, axes[axis])) < 1e-4,
                                "seam contact did not use the observer's physical axes");
                        require(std::abs(sample[hostile + VelocityRight + axis] * 12. - space.dot(velocity, axes[axis])) < 1e-4,
                                "seam contact did not use transported physical velocity");
                    }
                    return point;
                }
                throw std::runtime_error("spherical combat inputs did not acquire the nearby enemy");
            };
            auto last_seen = check_visible();
            if (i == 0) {
                require(world.jump(target), "could not jump across the seam observation");
                last_seen = check_visible();
                require(inputs->inputs.front().observation[hostile + VelocityUp] > .15f,
                        "the across-seam contact's upward speed was lost");
            }
            if (i != 0 || radius != minimum_closed_sphere_radius)
                continue;

            require(world.kill(target), "could not leave a last-seen enemy position");
            const auto &retained = world.inspect(bot)->combat_contacts;
            const auto dead_record = std::ranges::find(retained, target.ref, &CombatContactMemory::ref);
            require(dead_record != retained.end() && dead_record->confirmed_dead, "visible death did not publish its retained snapshot");
            last_seen = dead_record->point;
            for (unsigned tick = 1; tick < decision_ticks; ++tick)
                world.step();
            require(world.relocate_actor(bot, last_seen * -1), "could not place the observer opposite its last contact");
            require(world.set_tactical_order(bot, world.inspect(bot)->position, 0., 60., true),
                    "could not preserve a full-range contact memory");
            world.set_combat_objective(bot, {last_seen, CombatDuty::Assault});
            world.set_combat_rotation(bot, {.site = 1, .point = last_seen, .travel = 30.});
            const auto opposite_range = space.dist(world.inspect(bot)->position, last_seen) / 60.;
            const auto batch = inputs->batches;
            world.step();
            require(batch != inputs->batches, "no observation was submitted for an antipodal objective");
            const auto &sample = inputs->inputs.front().observation;
            require(sample[hostile + EverSeen] && !sample[hostile + Visible] &&
                    std::abs(sample[hostile + Range] - opposite_range) < 1e-4 &&
                    sample[ObjectiveRange] > .69f && sample[ObjectiveAssault] && sample[Rotation] && sample[TravelTime] > .3f,
                    "antipodal observations lost distance, history or objective context");
            for (unsigned feature : {hostile + Right, hostile + VelocityRight, ObjectiveRight + 0U, DestinationRight + 0U})
                require(sample[feature] == 0 && sample[feature + 1] == 0 && sample[feature + 2] == 0,
                        "antipodal observations emitted a direction without a unique short arc");
        }
    }
    std::cout << "PASS spherical combat inputs on 20 m and 96 m globes\n";
}

void projectile_threat_diplomacy(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto point = [&](double z) { return terrain.surface(terrain.space().from_fermi(0, z)); };
    for (const bool dangerous : {true, false}) {
        auto backend = std::make_unique<ForcedActions>();
        auto *inputs = backend.get();
        inputs->action = 0;
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Frozen);
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn("core:swordsman", 0, point(0), 0.);
        const auto caster = world.spawn("core:arcanist", 1, point(14), std::numbers::pi, ActorRole::Npc);
        require(bot && caster && world.set_ai(caster, false) && world.set_relation(1, 0, -1) &&
                world.set_relation(0, 1, dangerous ? 0 : -1) &&
                world.set_tactical_order(bot, point(0), 0., 6., true), "could not stage asymmetric diplomacy");
        world.set_combat_objective(bot, {point(0), CombatDuty::Hold, true});
        world.attach_combat_ai(&learner);
        for (unsigned i = 0; i < 18 && world.inspect(caster)->cooldown > 0; ++i)
            world.step();
        require(world.use_primary(caster, bot) && world.projectiles().empty(),
                "the fixture did not start the Arcane Bolt windup");
        const auto windup = static_cast<unsigned>(
            std::ceil(catalog.attacks.at("core:arcane_spell").minimum_charge / limits::step));
        for (unsigned i = 0; i <= windup && world.projectiles().empty(); ++i)
            world.step();
        require(world.projectiles().size() == 1, "the fixture did not launch an incoming shot");
        if (!dangerous)
            require(world.set_relation(1, 0, 0), "could not make the in-flight projectile harmless");
        const auto batch = inputs->batches;
        const double health = world.inspect(bot)->values.health();
        bool warned = false;
        for (unsigned i = 0; i < 60 && !world.projectiles().empty(); ++i) {
            world.step();
            warned |= !inputs->inputs.empty() && inputs->inputs.front().observation[ProjectileThreat] > 0;
        }
        require(inputs->batches > batch && world.projectiles().empty() &&
                (world.inspect(bot)->values.health() < health) == dangerous,
                "the fixture shot did not resolve under the launch faction's current diplomacy");
        require(warned == dangerous, "the projectile warning did not use the same hostility as projectile damage");
    }
}

void projectile_miss_learning(const fs::path &root, const Profiles &profiles, WeightSet weights) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto origin = terrain.surface(terrain.space().from_fermi(0, 0));
    const auto off_aim = terrain.surface(terrain.space().from_fermi(8, 7));
    for (const auto role : {std::string_view{"core:archer"}, std::string_view{"core:arcanist"}}) {
        const bool arrow = role == "core:archer";
        for (const bool penalize : {true, false}) {
            auto backend = std::make_unique<ForcedActions>();
            auto *scripted = backend.get();
            Learner learner(profiles, {}, std::move(backend), {.weights = weights, .aim_objective = AimObjective::Combat});
            learner.mode(Mode::Learn);
            World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
            world.reinforce_rate = 0;
            world.attach_combat_ai(&learner);
            const auto shooter = world.spawn(std::string(role), 0, origin, 0.);
            const auto enemy = world.spawn("core:archer", 1, off_aim, 0.);
            require(shooter && enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
                        world.set_tactical_order(shooter, origin, 0, 0, true, TacticalOrder::Combat::Native),
                    "could not stage an aimed shot away from the target");
            unsigned model = 0;
            const auto *profile = learner.profile(role, model);
            require(profile, "miss fixture had no combat profile");
            for (int tick = 0; tick < 120 && world.projectiles().empty(); ++tick) {
                const auto phase = world.inspect(shooter)->weapon.phase;
                scripted->action = action_for(*profile, phase == WeaponPhase::Draw || phase == WeaponPhase::Charge
                                                            ? Intent::Release : arrow ? Intent::Primary : Intent::Quick);
                world.step();
            }
            require(world.projectiles().size() == 1 && world.projectiles().front().learning_credit &&
                        world.set_ai(shooter, false),
                    "miss fixture did not launch a projectile with learning credit");
            const auto delayed = learner.stats().delayed_rewards;
            world.combat_miss_penalty = penalize;
            for (int tick = 0; tick < 180 && !world.projectiles().empty(); ++tick)
                world.step();
            const auto &stats = world.stats();
            require((arrow ? stats.projectile_arrows_missed : stats.projectile_magic_missed + stats.projectile_magic_expired) == 1 &&
                        stats.hits == 0,
                    "the setting changed the native outcome of an off-target projectile");
            require((learner.stats().delayed_rewards > delayed) == penalize,
                    "the in-flight miss did not use the current learning penalty setting");
        }
    }
}

void ranged_lead(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto at = [&](double x, double z) { return terrain.surface(terrain.space().from_fermi(x, z)); };
    for (const std::string role : {"core:archer", "core:arcanist"}) {
        auto backend = std::make_unique<ForcedActions>();
        auto *scripted = backend.get();
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Frozen);
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto shooter = world.spawn(role, 0, at(0, 0), 0.);
        const auto target = world.spawn("core:infiltrator", 1, at(-2, 18), 0., ActorRole::Npc);
        require(shooter && target && world.possess(target) && world.set_relation(0, 1, -1, true) &&
                world.teleport(shooter, at(0, 0)) && world.teleport(target, at(-2, 18)) &&
                world.set_tactical_order(shooter, at(0, 0), 0, 0, true, TacticalOrder::Combat::Native),
                "could not stage the crossing target");
        world.attach_combat_ai(&learner);
        unsigned model = 0;
        const auto *profile = learner.profile(role, model);
        require(profile, "crossing target fixture had no ranged profile");
        const auto full = role == "core:archer" ? bow_draw_time : magic_charge_time;
        for (unsigned tick = 0; tick < 130; ++tick) {
            world.player_intent({.east = tick >= 24 ? 1. : 0.});
            const auto &weapon = world.inspect(shooter)->weapon;
            auto intent = Intent::Route;
            if (!world.stats().shots && tick >= 39) {
                if (weapon.phase == WeaponPhase::Idle)
                    intent = Intent::Primary;
                else if (weapon.elapsed + 1e-9 >= full)
                    intent = Intent::Release;
            }
            scripted->action = action_for(*profile, intent);
            world.step();
            world.clear_sounds();
        }
        require(world.stats().shots == 1 && world.stats().hits == 1,
                "the held ranged shot did not lead a target crossing at 18 metres");
    }
}

void melee_miss_learning(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto at = [&](double north) { return terrain.surface(terrain.space().from_fermi(0, north)); };
    enum class Outcome { Miss, PenaltyOff, Hit, Interrupted };
    for (const auto outcome : {Outcome::Miss, Outcome::PenaltyOff, Outcome::Hit, Outcome::Interrupted}) {
        auto backend = std::make_unique<ForcedActions>();
        auto *scripted = backend.get();
        Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::Grokfast});
        learner.mode(Mode::Learn);
        unsigned model = 0;
        const auto *profile = learner.profile("core:swordsman", model);
        require(profile, "melee miss fixture had no combat profile");
        scripted->action = action_for(*profile, Intent::Primary);

        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        world.attach_combat_ai(&learner);
        const auto sword = world.spawn("core:swordsman", 0, at(0), 0.);
        const auto enemy = world.spawn("core:archer", 1, at(1.9), std::numbers::pi, ActorRole::Npc);
        require(sword && enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
                    world.set_tactical_order(sword, at(0), 0, 0, true, TacticalOrder::Combat::Native),
                "could not stage a learned sword swing");
        for (int tick = 0; tick < 120 && world.inspect(sword)->weapon.phase != WeaponPhase::Blade; ++tick)
            world.step();
        const auto &swing = world.inspect(sword)->weapon;
        const auto credit = swing.learning_credit;
        require(swing.phase == WeaponPhase::Blade && credit && world.set_ai(sword, false),
                "the swordsman did not start a swing with learning credit");

        const bool hit = outcome == Outcome::Hit;
        const auto before = learner.stats().delayed_rewards;
        world.combat_miss_penalty = outcome != Outcome::PenaltyOff;
        if (outcome == Outcome::Interrupted)
            world.suspend_combat_ai(sword, true);
        else if (!hit)
            require(world.teleport(enemy, at(8)), "the target could not leave blade reach");
        for (int tick = 0; tick < 45; ++tick)
            world.step();
        require(world.stats().melee == 1 && world.stats().blade_contacts == static_cast<unsigned>(hit) &&
                    world.inspect(sword)->weapon.phase == WeaponPhase::Idle,
                "the fixture did not resolve its intended blade contact");
        const auto rage = world.inspect(sword)->values.effective(Value::RageCurrent);
        require(hit ? rage > 0 && rage < 10 : rage == 0, "only a landed bot swing earns Rage before decay");
        const auto credit_records = 1U + (credit.aim_serial && credit.aim_serial != credit.serial);
        const auto expected = outcome == Outcome::Miss || hit ? credit_records : 0U;
        require(learner.stats().delayed_rewards - before == expected,
                "the swing should apply exactly one outcome reward for a hit or an enabled miss");
    }
}

void independent_aim_and_pressure(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto at = [&](double right, double north) { return terrain.surface(terrain.space().from_fermi(right, north)); };
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.aim_objective = AimObjective::Combat});
    learner.mode(Mode::Frozen);
    unsigned model = 0;
    const auto *profile = learner.profile("core:infiltrator", model);
    require(profile, "aim fixture had no Infiltrator policy");
    scripted->action = action_for(*profile, Intent::Wait);
    World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    world.attach_combat_ai(&learner);
    const auto bot = world.spawn("core:infiltrator", 0, at(0, 0), 0.);
    const auto enemy = world.spawn("core:infiltrator", 1, at(.14, 2.), std::numbers::pi, ActorRole::Npc);
    require(bot && enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
            world.set_actor_value(bot, Value::EnergyCurrent, 32.) && world.set_actor_value(bot, Value::EnergyRegen, 0.) &&
            world.set_actor_value(enemy, Value::EnergyCurrent, 60.) && world.set_actor_value(enemy, Value::EnergyRegen, 0.) &&
            world.set_tactical_order(bot, at(0, 0), 12., 12., true, TacticalOrder::Combat::Adaptive),
            "could not stage the Infiltrator aim fixture");
    learner.inspect_actor(bot.ref);
    for (int i = 0; i < 48; ++i)
        world.step();
    const auto *trace = learner.inspection();
    require(trace && trace->current_target == enemy.ref && trace->input.observation[TargetYawError] > 0 &&
            trace->input.observation[TargetPitchError] < 0, "aim errors do not describe the selected enemy");
    const auto &inputs = trace->input.observation;
    const auto *contact = inputs.data() + contact_offset(contacts_per_side);
    const auto encoded_pool = [](double value) {
        return static_cast<float>(std::log1p(value) / std::log1p(ActorValues::max_pool));
    };
    require(trace->input.model == model && inputs[AbilityResourceFraction] == .32f &&
                inputs[AbilityResource] == encoded_pool(32.) && inputs[AbilityResourceCapacity] == encoded_pool(100.) &&
                trace->contacts[contacts_per_side] == enemy.ref && contact[FirstClass + model] == 1.f &&
                contact[CurrentResource] == encoded_pool(60.) && contact[ResourceCapacity] == encoded_pool(100.),
            "self and contact power slots carry Energy alongside the existing class identities");
    require(learner.stats().missed_melee_openings > 0 && !world.stats().melee,
            "waiting through an aligned, safe opening did not register");

    const double max_health = world.inspect(bot)->values.effective(Value::MaxHealth);
    require(world.set_actor_value(bot, Value::HealthCurrent, max_health * .25), "could not stage a wounded bot");
    for (int i = 0; i < 6; ++i)
        world.step();
    const auto wounded_waits = learner.stats().missed_melee_openings;
    for (int i = 0; i < 9; ++i)
        world.step();
    require(learner.stats().missed_melee_openings == wounded_waits, "a wounded bot was penalized for waiting");
    require(world.set_actor_value(bot, Value::HealthCurrent, max_health), "could not restore the bot's health");
    scripted->action = action_for(*profile, Intent::Backstep);
    for (int i = 0; i < 12; ++i)
        world.step();
    require(learner.stats().giving_ground_ticks > 0 && world.teleport(bot, at(0, 0)),
            "backstepping out of a safe engagement did not register");

    scripted->action = action_for(*profile, Intent::Primary);
    scripted->aim = aim_score(Intent::AimRight);
    for (int i = 0; i < 45 && world.inspect(bot)->weapon.phase != WeaponPhase::Blade; ++i)
        world.step();
    const auto &blade = world.inspect(bot)->weapon;
    require(blade.phase == WeaponPhase::Blade && blade.yaw > .09 && learner.stats().turn_and_attack == 1,
            "the native blade did not start in the new aim direction on the combined decision");
}

void inference_deadline(const Profiles &profiles) {
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    scripted->busy = true;
    scripted->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    Sample sample;
    sample.actor = 42;
    sample.engaged = true;
    const auto slot = action_for(profiles[0], Intent::Primary);
    sample.mask = 1U << slot;
    sample.input.observation[Health] = .42f;
    learner.inspect_actor(sample.actor);
    learner.tick(1, std::span(&sample, 1));
    learner.tick(2, {});
    require(learner.choice(42, 2) && learner.choice(42, 2)->intent == Intent::Primary &&
                learner.stats().missed == 1 && learner.stats().cpu_inferences == 1,
            "late GPU batch did not use the network on CPU");
    const auto *cpu = learner.inspection();
    require(cpu && !cpu->gpu && cpu->action == slot && cpu->tick == 2 && cpu->mask == sample.mask &&
            cpu->input.observation[Health] == .42f && cpu->layers.dense_input[Health] == .42f,
            "inspection did not capture the CPU fallback observation and action");
    sample.actor = 43;
    learner.inspect_actor(sample.actor);
    require(!learner.inspection(), "inspection exposed another actor's decision after changing selection");
    learner.tick(3, std::span(&sample, 1));
    require(learner.choice(43, 3) && learner.choice(43, 3)->intent == Intent::Primary,
            "a busy device dropped the next network decision");
    scripted->busy = false;
    learner.tick(4, {});
    require(learner.stats().decisions[0] == 2, "late GPU output overwrote a decision already executed on CPU");
    scripted->action = slot;
    learner.tick(5, std::span(&sample, 1));
    learner.tick(6, {});
    const auto *gpu = learner.inspection();
    require(gpu && gpu->gpu && gpu->tick == 6 && gpu->output.scores[slot] == 1.f &&
            gpu->layers.dense_input[Health] == sample.input.observation[Health],
            "inspection did not preserve the GPU output and its submitted inputs");

    learner.set_fast_forward(true);
    learner.tick(7, std::span(&sample, 1));
    require(learner.choice(43, 7) && learner.choice(43, 7)->intent == Intent::Primary &&
                learner.stats().missed == 1 && learner.stats().cpu_inferences == 3,
            "fast-forward waited on the GPU for an inference result");
    learner.set_fast_forward(false);
    learner.tick(10, std::span(&sample, 1));
    learner.tick(11, {});
    require(learner.inspection() && learner.inspection()->gpu && learner.inspection()->tick == 11,
            "resuming did not restore GPU inference");
}

void mixed_teams(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double z) { return terrain.surface(space.from_fermi(0., z)); };
    auto backend = std::make_unique<ForcedActions>();
    backend->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    const auto a = world.spawn("core:swordsman", 0, point(0), 0.);
    const auto b = world.spawn("core:swordsman", 1, point(2.2), std::numbers::pi);
    require(a && b && world.teleport(a, point(0)) && world.teleport(b, point(2.2)) && world.set_relation(0, 1, -1, true) &&
            world.set_tactical_order(a, point(0), 10., 12., true, TacticalOrder::Combat::Adaptive) &&
            world.set_tactical_order(b, point(2.2), 10., 12., true, TacticalOrder::Combat::Adaptive),
            "could not stage a neural and a scripted team");
    FactionModes modes{Mode::Frozen, Mode::Off};
    world.attach_combat_ai(&learner, modes);
    const auto advance = [&](Handle neural) {
        for (unsigned i = 0; i < 55 && !learner.last_choice(neural.ref); ++i)
            world.step();
    };
    advance(a);
    require(learner.last_choice(a.ref) && !learner.last_choice(b.ref), "the learner controlled the scripted team");
    for (int i = 0; i < 24 && world.stats().melee == 0; ++i)
        world.step();
    require(world.stats().melee != 0, "a scripted opponent could not use native combat");
    modes = {Mode::Off, Mode::Frozen};
    world.attach_combat_ai(&learner, modes);
    require(!learner.last_choice(a.ref) && !learner.last_choice(b.ref), "switching teams retained old decisions");
    advance(b);
    require(!learner.last_choice(a.ref) && learner.last_choice(b.ref), "swapping sides did not transfer neural control");
}

void switch_models_in_combat(const fs::path &root, Profiles profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double z) { return terrain.surface(space.from_fermi(0., z)); };
    for (auto &profile : profiles)
        if (profile.base == "core:oathkeeper")
            profile.count = 1; // Route only, including during exploration.
    auto old_backend = std::make_unique<ForcedActions>();
    auto new_backend = std::make_unique<ForcedActions>();
    old_backend->action = new_backend->action = 0;
    Learner outgoing(profiles, {}, std::move(old_backend));
    Learner incoming(std::move(profiles), {}, std::move(new_backend), {.weights = WeightSet::Grokfast});
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    const auto a = world.spawn("core:oathkeeper", 0, point(0), 0.);
    const auto b = world.spawn("core:oathkeeper", 1, point(6), std::numbers::pi);
    require(a && b && world.teleport(a, point(0)) && world.teleport(b, point(6)) && world.set_relation(0, 1, -1, true) &&
            world.set_tactical_order(a, point(0), 0., 12., true, TacticalOrder::Combat::Native) &&
            world.set_tactical_order(b, point(6), 0., 12., true, TacticalOrder::Combat::Native),
            "could not stage two hostile bots for a live model switch");
    const FactionModes modes{Mode::Learn, Mode::Frozen};
    const auto sees_enemy = [](const Learner &learner, Handle bot, Handle enemy) {
        const auto *choice = learner.last_choice(bot.ref);
        return choice && choice->contacts.enemy == enemy.ref;
    };
    world.attach_combat_ai(&outgoing, modes);
    for (unsigned i = 0; i < 2 * sight_refresh_ticks &&
            (!sees_enemy(outgoing, a, b) || !sees_enemy(outgoing, b, a)); ++i)
        world.step();
    require(sees_enemy(outgoing, a, b) && sees_enemy(outgoing, b, a) && !world.stats().judgments,
            "the outgoing model did not establish both visible contacts");

    world.attach_combat_ai(&incoming, modes);
    require(!outgoing.last_choice(a.ref) && !outgoing.last_choice(b.ref) &&
            !incoming.last_choice(a.ref) && !incoming.last_choice(b.ref),
            "the model switch kept decisions from the outgoing model");
    for (unsigned i = 0; i <= decision_ticks; ++i) {
        require(world.combat_ai_controller() == &incoming && world.combat_mode(0) == Mode::Learn &&
                world.combat_mode(1) == Mode::Frozen, "a bot team changed modes during the model switch");
        world.step();
    }
    require(sees_enemy(incoming, a, b) && sees_enemy(incoming, b, a),
            "the incoming model lost sight of enemies that were already visible");
    require(!world.stats().judgments && !world.stats().melee, "the model switch let bots use scripted attacks");

    world.attach_combat_ai(nullptr);
    for (unsigned i = 0; i < sight_refresh_ticks && !world.stats().judgments; ++i)
        world.step();
    require(world.stats().judgments != 0, "scripted combat could not attack in the model switch fixture");
}

void independent_team_models(const fs::path &root, Profiles profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double z) { return terrain.surface(space.from_fermi(0., z)); };
    for (auto &profile : profiles)
        if (profile.base == "core:oathkeeper")
            profile.count = 1;
    auto backend_a = std::make_unique<ForcedActions>();
    auto backend_b = std::make_unique<ForcedActions>();
    auto backend_c = std::make_unique<ForcedActions>();
    backend_a->action = backend_b->action = backend_c->action = 0;
    Learner first(profiles, {}, std::move(backend_a));
    Learner second(profiles, {}, std::move(backend_b), {.weights = WeightSet::Grokfast});
    Learner replacement(profiles, {}, std::move(backend_c));
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    const auto a = world.spawn("core:oathkeeper", 0, point(0), 0.);
    const auto b = world.spawn("core:oathkeeper", 1, point(6), std::numbers::pi);
    require(a && b && world.teleport(a, point(0)) && world.teleport(b, point(6)) &&
                world.set_relation(0, 1, -1, true) &&
                world.set_tactical_order(a, point(0), 0., 12., true, TacticalOrder::Combat::Native) &&
                world.set_tactical_order(b, point(6), 0., 12., true, TacticalOrder::Combat::Native),
            "could not stage independent team models");
    const FactionModes modes{Mode::Learn, Mode::Learn};
    World::FactionLearners assignments{&first, &second};
    world.attach_combat_ai(assignments, modes);
    for (unsigned i = 0; i < 2 * sight_refresh_ticks && (!first.last_choice(a.ref) || !second.last_choice(b.ref)); ++i)
        world.step();
    const auto *choice_a = first.last_choice(a.ref);
    const auto *choice_b = second.last_choice(b.ref);
    require(choice_a && choice_b && choice_a->credit && choice_b->credit &&
                !first.last_choice(b.ref) && !second.last_choice(a.ref) &&
                first.owns(choice_a->credit) && !second.owns(choice_a->credit) &&
                second.owns(choice_b->credit) && !first.owns(choice_b->credit),
            "each team's decisions and replay credit must stay with its own learner");
    const auto delayed = world.retain_objective_credit(choice_a->credit);
    require(bool(delayed), "could not retain the original team's delayed reward");
    const auto second_tick = choice_b->tick;
    assignments[0] = &replacement;
    world.attach_combat_ai(assignments, modes);
    require(world.combat_ai_controller(0) == &replacement && world.combat_ai_controller(1) == &second &&
                second.last_choice(b.ref) && second.last_choice(b.ref)->tick == second_tick &&
                !first.last_choice(a.ref),
            "changing one model disturbed the other team's live decision");
    const auto before = first.stats().objective_rewards;
    world.reward_objective(delayed, .2f);
    require(first.stats().objective_rewards == before + 1 && second.stats().objective_rewards == 0 &&
                replacement.stats().objective_rewards == 0,
            "a delayed reward did not return to its original model");
    assignments.fill(nullptr);
    world.attach_combat_ai(assignments, FactionModes{});
    const std::array contributors{delayed};
    world.reward_objective_pool(contributors, .2f);
    require(first.stats().objective_rewards == before + 2,
            "a delayed pooled reward was lost after all teams left adaptive combat");
    world.attach_combat_ai(nullptr);
}

void mixed_faction_learning(const Profiles &profiles) {
    Learner learner(profiles, {});
    FactionModes modes{Mode::Learn, Mode::Frozen, Mode::Off};
    learner.configure_factions(modes, true);
    learner.inspect_actor(902);
    const auto initial = learner.digest();
    std::array<Sample, 3> samples{};
    for (unsigned i = 0; i < samples.size(); ++i) {
        samples[i].actor = 901 + i;
        samples[i].faction = i;
        samples[i].input.observation[0] = .8f;
        samples[i].engaged = true;
    }
    std::uint64_t tick = 1;
    while (tick < 310 && learner.digest() == initial) {
        if (tick % 3 == 1) {
            learner.tick(tick, samples);
            const auto *learning = learner.last_choice(901);
            const auto *frozen = learner.last_choice(902);
            require(learning && learning->credit && frozen && !frozen->credit && !learner.last_choice(903),
                    "mixed teams recorded credit for a frozen or scripted faction");
            learner.reward(learning->credit, .5f);
        } else {
            learner.tick(tick, {});
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        ++tick;
    }
    require(learner.digest() != initial && learner.stats().cpu_updates > 0, "mixed-mode learner did not update its live weights");
    const auto expected = initial_weights(12371U);
    const auto check_frozen = [&] {
        const auto *trace = learner.inspection();
        return trace && trace->revision == 1 && infer(expected, trace->input).scores == trace->output.scores;
    };
    learner.tick(tick++, samples);
    require(check_frozen(), "a Frozen faction used the learning faction's updated weights");
    modes[2] = Mode::Learn;
    learner.configure_factions(modes, false);
    learner.tick(tick, samples);
    require(check_frozen() && learner.last_choice(903) && learner.last_choice(903)->credit,
            "changing another faction refreshed the existing Frozen snapshot");
}

void spawn_roster_filters(const fs::path &root) {
    auto catalog = load_catalog(root / "assets", root / "user");
    catalog.scenario.reinforce_seconds = 1.;
    const Terrain terrain(catalog.maps.front(), 16309);
    SpawnRosters rosters;
    for (auto &team : rosters)
        team.emplace();
    rosters[0] = std::vector<std::string>{"core:archer"};
    World world(catalog, terrain, true, 30, std::nullopt, true, rosters);
    require(world.factions()[0].alive > 0 && !world.factions()[1].alive, "initial deployment ignored team spawn classes");
    for (const auto body : world.actors()) {
        const auto *unit = world.inspect(body);
        if (unit && unit->role == ActorRole::Animal)
            continue;
        require(unit && unit->faction == 0 && unit->base == "core:archer", "an unlisted class entered the opening roster");
    }
    require(!world.spawn("core:cleric", 0) && !world.spawn_reinforcement("core:archer", 1) &&
            !world.start_player("core:archer", 1), "a new deployment bypassed the team roster");
    rosters[1] = std::vector<std::string>{"core:cleric"};
    world.set_spawn_rosters(rosters);
    for (unsigned tick = 0; tick < 65 && !world.factions()[1].alive; ++tick)
        world.step();
    require(world.factions()[1].alive > 0 && !world.factions()[2].alive,
            "reopening a team did not restore reinforcement or a closed team starved the queue");
    for (const auto body : world.actors())
        if (const auto *unit = world.inspect(body); unit && unit->faction == 1)
            require(unit->base == "core:cleric", "reinforcement selected a class outside the whitelist");
}

void native_movement(const fs::path &root, Profiles profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 8147);
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    unsigned model = 0;
    for (auto &profile : profiles) {
        if (profile.base == "core:swordsman") {
            profile.intents = {Intent::Route, Intent::Jump, Intent::Sprint};
            profile.count = 3;
            break;
        }
        ++model;
    }
    Learner learner(std::move(profiles), {}, std::move(backend));
    learner.mode(Mode::Learn);
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    // Exercise the *native* leash before handing the exact same post to
    // the learner. The catalog's Lua controller owns its own orders and
    // clears the post during its first controls sample.
    world.set_actor_control_source({});
    world.reinforce_rate = 0;
    const auto &space = terrain.space();
    const auto spawn = [&](const char *role, int faction, double north) {
        const auto point = terrain.surface(space.from_fermi(0, north));
        const auto actor = world.spawn(role, faction, point, 0);
        require(actor && world.teleport(actor, point), "failed to stage combat learner movement");
        return actor;
    };
    const auto bot = spawn("core:swordsman", 0, 0);
    const auto enemy = spawn("core:swordsman", 1, 9);
    const auto post = world.inspect(bot)->position;
    constexpr double leash = 1.;
    require(world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
            world.set_tactical_order(bot, post, leash, 12., false, TacticalOrder::Combat::Adaptive, {}, true),
            "failed to stage a posted defender and a hostile outside the leash");
    for (int tick = 0; tick < 20; ++tick)
        world.step();
    require(world.inspect(bot)->tactical_order && !world.inspect(bot)->target &&
            space.dist(world.inspect(bot)->position, post) < .1,
            "native defender lost its post or pursued outside its leash");

    world.attach_combat_ai(&learner);
    for (int tick = 0; tick < 60 && !learner.stats().jumps; ++tick)
        world.step();
    require(learner.stats().jumps > 0 && world.inspect(bot)->airborne, "bot jump did not enter native flight");
    scripted->action = 2;
    const auto outside_post = [&] { return space.dist(world.inspect(bot)->position, post) > leash + .5; };
    for (int tick = 0; tick < 90 && (!learner.stats().sprint_ticks || !outside_post()); ++tick)
        world.step();
    require(outside_post() && learner.stats().sprint_ticks && world.inspect(bot)->values.stamina() < 100,
            "learned defender did not sprint beyond the scripted leash");
    const auto before_outside = learner.stats().decisions[model];
    for (unsigned tick = 0; tick < 3 * decision_ticks; ++tick)
        world.step();
    require(outside_post() && learner.stats().decisions[model] > before_outside && !scripted->inputs.empty() &&
            scripted->inputs.front().observation[ObjectiveHold] &&
            scripted->inputs.front().observation[ObjectiveRange] > 0.f,
            "the bot lost combat decisions or its Hold duty outside the scripted leash");
    require(world.possess(bot) && !learner.last_choice(bot.ref), "possession retained a learned command");
    const auto before = learner.stats().decisions[model];
    for (int i = 0; i < 6; ++i)
        world.step();
    require(learner.stats().decisions[model] == before, "learner issued a decision for a possessed actor");
    require(sandbox_map("core:sunward_basin"), "sandbox map scope changed");
}

void tactical_freedom(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double right, double north) { return terrain.surface(space.from_fermi(right, north)); };

    for (const auto mode : {Mode::Off, Mode::Frozen, Mode::Learn}) {
        Learner learner(profiles, {});
        FactionModes modes{};
        modes[0] = mode;
        World world(catalog, terrain, false, 24, std::span<const PropPlacement>{}, false);
        // This A/B compares native company morale and learned independence.
        // The external policy owns movement without running the company plan.
        world.set_actor_control_source({});
        world.reinforce_rate = 0;
        world.combat = false;
        const auto bot = world.spawn("core:swordsman", 0, point(0, 0), 0.);
        require(bot && world.set_actor_value(bot, Value::HealthCurrent, 20.) &&
                world.set_actor_value(bot, Value::MoraleBias, -1.) && world.set_relation(0, 1, -1, true),
                "could not stage a wounded, outnumbered bot");
        for (unsigned i = 0; i < 10; ++i) {
            const auto enemy = world.spawn("core:swordsman", 1, point((int(i % 5) - 2) * 1.8, 9. + i / 5 * 2.),
                                           std::numbers::pi, ActorRole::Npc);
            require(enemy && world.set_ai(enemy, false), "could not stage the opposing force");
        }
        world.attach_combat_ai(&learner, modes);
        world.replan();
        for (int i = 0; i < 48; ++i)
            world.step();
        const auto *actor = world.inspect(bot);
        const auto company = std::ranges::find(world.squads(), actor->squad, &Squad::id);
        require(company != world.squads().end() && company->ratio < .58 && actor->values.morale < .43,
                "retreat fixture did not produce low morale and overwhelming opposition");
        if (mode == Mode::Off) {
            require(company->state == ActorState::Retreating && actor->state == ActorState::Retreating,
                    "scripted bots lost their morale retreat");
        } else {
            require(company->state != ActorState::Retreating && actor->state != ActorState::Retreating,
                    "a neural bot was forced to retreat by morale or relative strength");
        }
    }

    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.aim_objective = AimObjective::Combat});
    learner.mode(Mode::Frozen);
    const auto exercise = [&](const char *role, Intent intent, auto completed, const char *failure) {
        World world(catalog, terrain, false, 4, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn(role, 0, point(0, 0), 0.);
        require(bot && world.teleport(bot, point(0, 0)) &&
                world.set_tactical_order(bot, point(0, 0), 0, 0, false, TacticalOrder::Combat::Adaptive),
                "could not stage an isolated neural bot");
        world.attach_combat_ai(&learner);
        unsigned model = 0;
        const auto *profile = learner.profile(role, model);
        require(profile, "isolated bot has no neural profile");
        scripted->action = intent >= Intent::RightBumper
            ? ability_action(static_cast<unsigned>(intent) - first_ability_action) : action_for(*profile, intent);
        for (int tick = 0; tick < 36; ++tick) {
            world.step();
            if (completed(*world.inspect(bot)))
                return;
        }
        require(false, failure);
    };
    exercise("core:swordsman", Intent::Guard, [](const Actor &actor) { return actor.guard_raise > .5; },
             "an isolated neural bot could not raise its shield");
    exercise("core:infiltrator", Intent::Sneak, [](const Actor &actor) { return actor.sneaking; },
             "an isolated neural bot could not enter Sneak");
    exercise("core:swordsman", Intent::Sprint, [&](const Actor &actor) {
        return actor.sprinting && space.dist(actor.position, point(0, 0)) > .2;
    }, "an isolated neural bot could not sprint without an enemy");
    exercise("core:swordsman", Intent::Primary, [](const Actor &actor) { return actor.weapon.phase == WeaponPhase::Blade; },
             "an isolated neural bot could not start a native blade action");
    exercise("core:arcanist", Intent::LeftBumper, [&](const Actor &actor) {
        return space.dist(actor.position, point(0, 0)) > 4.;
    }, "an isolated neural bot could not Blink outside the scripted threat context");
    exercise("core:infiltrator", Intent::RightBumper, [](const Actor &actor) { return actor.primed_poison; },
             "an isolated neural bot could not prepare Wound Poison");
}

void mount_checkpoint_migration() {
    // Fixed v17 payload sizes independently pin all historical families. A
    // constant payload exercises shared unpacking without reproducing its packer.
    constexpr std::array<unsigned, static_cast<unsigned>(WeightSet::AutonomousComplex)> old_parameters{
        34881 * classes, 34881 * classes, 63425 * classes, 100673 * classes, 696641 * classes,
        980807, 981367, 982487, 982487, 2680244, 24516358, 36617606};
    for (unsigned model = 0; model < old_parameters.size(); ++model) {
        const auto &spec = combat_model(static_cast<WeightSet>(model));
        const auto &layout = network_layout(spec.size);
        const unsigned components = layout.components();
        std::vector<float> payload(old_parameters[model], .125f);
        const auto digest = combat_ai::hash_bytes(std::as_bytes(std::span(payload)), 5);
        std::stringstream checkpoint(std::ios::in | std::ios::out | std::ios::binary);
        checkpoint.write(reinterpret_cast<const char *>(payload.data()), payload.size() * sizeof(float));
        std::vector<float>().swap(payload);
        const CheckpointHeader header{spec.perception_version, 0, digest, 5,
                                      {.trained = 5, .updates = {11, 0, 7}}};
        const auto bank = std::make_unique<ModelWeights>(spec);
        const bool migrated = read_checkpoint_weights(checkpoint, spec, *bank, header);
        if (!migrated)
            std::cerr << "Mount migration family " << weight_set_names[model] << " payload " << old_parameters[model] << '\n';
        require(migrated, "a v17 model failed mount-input migration");
        const auto zero = [](std::span<const float> values) {
            return std::ranges::all_of(values, [](float value) { return value == 0.f; });
        };
        const unsigned mount_columns = mount_context_features / components;
        for (unsigned role = 0; role < classes; ++role) {
            const auto weights = (*bank)[role];
            for (unsigned row = 0; row < layout.width; ++row) {
                const auto dense = weights.subspan(row * (layout.encoded_features + 1) * components,
                                                    (layout.encoded_features + 1) * components);
                require(dense.front() == .125f && dense.back() == .125f &&
                            zero(dense.subspan((layout.water_column() - mount_columns) * components,
                                               mount_context_features)),
                        "migration altered learned dense weights or activated new mount inputs");
            }
            for (unsigned row = 0; row < contact_width; ++row) {
                const auto contact = weights.subspan((layout.contact_encoder_offset + row * (contact_features + 1)) * components);
                require(contact.front() == .125f && contact[contact_features * components] == .125f &&
                            zero(contact.subspan(pre_mount_contact_features * components, 2 * components)),
                        "migration altered contact weights or activated new contact mount inputs");
            }
            require(weights[layout.lstm_offset * components] == .125f &&
                        weights[(layout.output_offset + mount_action * (layout.width + 1)) * components] == .125f &&
                        zero(weights.subspan((layout.focus_offset + (2 + pre_mount_contact_features) * (layout.width + 1)) * components,
                                              2 * (layout.width + 1) * components)) &&
                        zero(weights.subspan((layout.retention_offset + (1 + pre_mount_contact_features) * (layout.width + 1)) * components,
                                              2 * (layout.width + 1) * components)),
                    "migration changed existing heads or activated added mount scorer coefficients");
        }
    }
}

void water_checkpoint_migration() {
    // Pin actual v18 payload sizes instead of reproducing the new layout.
    constexpr std::array<unsigned, static_cast<unsigned>(WeightSet::AutonomousComplex)> previous{
        35157 * classes, 35157 * classes, 63829 * classes, 101205 * classes, 698197 * classes,
        985939, 986499, 987619, 987619, 2688972, 24525086, 36626334};
    for (unsigned model = 0; model < previous.size(); ++model) {
        const auto &spec = combat_model(static_cast<WeightSet>(model));
        const auto &layout = network_layout(spec.size);
        const auto components = layout.components();
        std::vector<float> payload(previous[model], .125f);
        const auto digest = hash_bytes(std::as_bytes(std::span(payload)), 5);
        std::stringstream stream(std::ios::in | std::ios::out | std::ios::binary);
        stream.write(reinterpret_cast<const char *>(payload.data()), payload.size() * sizeof(float));
        std::vector<float>().swap(payload);
        const CheckpointHeader header{spec.mount_version, 0, digest, 5, {.trained = 5}};
        const auto bank = std::make_unique<ModelWeights>(spec);
        require(read_checkpoint_weights(stream, spec, *bank, header), "a v18 family failed water-input migration");
        for (unsigned role = 0; role < classes; ++role) {
            const auto weights = (*bank)[role];
            for (unsigned row = 0; row < layout.width; ++row) {
                const auto dense = weights.subspan(row * (layout.encoded_features + 1) * components,
                                                   (layout.encoded_features + 1) * components);
                require(dense.front() == .125f && dense.back() == .125f &&
                    dense[layout.perception_column() * components] == .125f &&
                    std::ranges::all_of(dense.subspan(layout.water_column() * components,
                        layout.water_columns() * components), [](float value) { return value == 0; }),
                    "water migration changed learned inputs or activated the new complex feature");
            }
            require(weights[layout.lstm_offset * components] == .125f &&
                    weights[layout.output_offset * components] == .125f && weights.back() == .125f,
                    "water migration changed recurrent or output weights");
        }
    }
}

void search_count_checkpoint_migration() {
    constexpr std::array<unsigned, static_cast<unsigned>(WeightSet::AutonomousComplex)> previous_sizes{
        35221 * classes, 35221 * classes, 63925 * classes, 101333 * classes, 698581 * classes,
        986707, 987267, 988387, 988387, 2707794, 24522690, 36623938};
    for (unsigned family = 0; family < previous_sizes.size(); ++family) {
        const auto &spec = combat_model(static_cast<WeightSet>(family));
        const auto &layout = network_layout(spec.size);
        const unsigned components = layout.components();
        const NetworkLayout previous{layout.width, layout.encoded_features - search_count_features, layout.complex_input,
            layout.full_complex, layout.duel, layout.gated_residual, contact_features, layout.complex_aim,
            layout.terrain_sensing, true, true, true, false, false};
        const unsigned shared = spec.shared_parameters() - (spec.shared ?
            search_count_features * (layout.width - width) * components : 0);
        require(shared + classes * (previous.weight_words() + (spec.fourier_aim ? fourier_aim_parameters : 0) - shared) ==
                    previous_sizes[family], "fixed pre-census payload sizes match the historical layouts");
        std::vector<float> payload(previous_sizes[family], .125f);
        const CheckpointHeader header{spec.fourier_free_version, 0,
            hash_bytes(std::as_bytes(std::span(payload)), 5), 5, {.trained = 5, .updates = {11, 0, 7}}};
        std::stringstream stream(std::ios::in | std::ios::out | std::ios::binary);
        stream.write(reinterpret_cast<const char *>(payload.data()), payload.size() * sizeof(float));
        const auto bank = std::make_unique<ModelWeights>(spec);
        require(read_checkpoint_weights(stream, spec, *bank, header), "pre-census checkpoint migrates for every family");
        for (unsigned role = 0; role < classes; ++role) {
            const auto weights = (*bank)[role];
            for (unsigned row = 0; row < layout.width; ++row) {
                const auto dense = weights.subspan(row * (layout.encoded_features + 1) * components,
                                                   (layout.encoded_features + 1) * components);
                require(std::ranges::all_of(dense.subspan(layout.count_column() * components,
                            search_count_features * components), [](float value) { return value == 0; }),
                        "new census columns start neutral on migration");
                require(std::ranges::all_of(dense.subspan(layout.water_column() * components,
                            layout.water_columns() * components), [](float value) { return value == .125f; }) &&
                            dense.front() == .125f && dense.back() == .125f,
                        "encoder expansion preserves all learned water components, existing inputs and biases");
            }
            require(weights[layout.lstm_offset * components] == .125f && weights.back() == .125f,
                    "census migration preserves recurrent and retention weights");
        }
    }
}

void full_complex_checkpoint_migration(const Profiles &profiles) {
    // Fixed v19 sizes pin the files written before Fourier removal. Vary each
    // class's tail so misplaced geometry, attention or steering weights fail.
    constexpr std::array families{WeightSet::GrokfastFullComplex, WeightSet::GrokfastFullComplexDuel,
                                  WeightSet::GrokfastFullComplexGated};
    constexpr std::array old_sizes{2689740u, 24525854u, 36627102u};
    for (unsigned family = 0; family < families.size(); ++family) {
        const auto &spec = combat_model(families[family]);
        const auto &layout = network_layout(spec.size);
        require(layout.complex_aim && !layout.legacy_fourier && layout.contact_geometry_offset == layout.base_parameters,
                "a Full Complex model still allocates Fourier parameters or lacks complex steering");
        {
            Learner learner(profiles, {}, std::make_unique<ForcedActions>(), {.weights = families[family]});
            require(learner.aim_objective(false) == AimObjective::Complex && learner.aim_objective(true) == AimObjective::Complex,
                    "a Full Complex model did not default to complex steering for melee and ranged aim");
        }
        bool rejected = false;
        try {
            Learner learner(profiles, {}, std::make_unique<ForcedActions>(),
                            {.weights = families[family], .aim_objective = AimObjective::Fourier});
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected, "a Full Complex model still accepts the removed Fourier aim objective");
        const NetworkLayout previous{layout.width, layout.encoded_features - search_count_features - (layout.duel ? 0 : complex_aim_inputs),
            layout.complex_input, true, layout.duel, layout.gated_residual, contact_features,
            layout.duel, layout.terrain_sensing, true, true, true, true};
        const unsigned shared = spec.shared_parameters() - 960 - (layout.duel ? 0 : 960);
        const unsigned class_words = previous.weight_words();
        require(shared + classes * (class_words - shared) == old_sizes[family], "v19 fixture layout drifted");
        std::vector<float> payload(old_sizes[family], .125f);
        for (unsigned role = 0; role < classes; ++role) {
            const unsigned extra = shared + role * (class_words - shared) + previous.base_parameters * 2 - shared;
            for (unsigned word = 0; word < class_words - previous.base_parameters * 2; ++word)
                payload[extra + word] = .01f * (role + 1) + .00001f * (word % 1000);
        }
        const CheckpointProgress progress{.trained = 5, .updates = {11, 0, 7}};
        const CheckpointHeader header{spec.water_version, 0, hash_bytes(std::as_bytes(std::span(payload)), 5), 5, progress};
        std::stringstream stream(std::ios::in | std::ios::out | std::ios::binary);
        stream.write(reinterpret_cast<const char *>(payload.data()), payload.size() * sizeof(float));
        const auto bank = std::make_unique<ModelWeights>(spec);
        require(read_checkpoint_weights(stream, spec, *bank, header), "a v19 Full Complex checkpoint failed migration");
        for (unsigned role = 0; role < classes; ++role) {
            const auto weights = (*bank)[role];
            const unsigned extra = shared + role * (class_words - shared) + previous.base_parameters * 2 - shared;
            const auto same_section = [&](unsigned old_start, unsigned new_start, unsigned coefficients) {
                return std::ranges::equal(std::span(payload).subspan(extra + 2 * (old_start - previous.base_parameters),
                                                                    2 * coefficients),
                                          weights.subspan(2 * new_start, 2 * coefficients));
            };
            require(same_section(previous.contact_geometry_offset, layout.contact_geometry_offset,
                                 complex_contact_parameters + previous.attention_parameters),
                    "Fourier removal changed contact geometry or attention weights");
            require(same_section(previous.search_offset, layout.search_offset, previous.parameters - previous.search_offset),
                    "Fourier removal changed search or contact-retention weights");
            if (layout.duel)
                require(same_section(previous.complex_aim_offset, layout.complex_aim_offset,
                                     previous.search_offset - previous.complex_aim_offset),
                        "Fourier removal changed learned complex steering or terrain request weights");
            else {
                require(std::ranges::all_of(weights.subspan(2 * layout.complex_aim_offset,
                            2 * (layout.terrain_sense_offset - layout.complex_aim_offset)), [](float v) { return v == 0; }),
                        "new complex steering heads did not start from the native aim prior");
                for (unsigned row = 0; row < layout.width; ++row)
                    require(std::ranges::all_of(weights.subspan(2 * (row * (layout.encoded_features + 1) +
                                layout.complex_aim_column()), 2 * complex_aim_inputs), [](float v) { return v == 0; }),
                            "new complex steering encoder columns were not neutral on migration");
            }
        }
        std::stringstream saved(std::ios::in | std::ios::out | std::ios::binary);
        write_checkpoint(saved, spec, *bank, 123, progress);
        const auto saved_header = read_checkpoint_header(saved);
        require(saved_header && saved_header->version == spec.version && saved_header->progress.trained == progress.trained &&
                    saved_header->progress.updates == progress.updates,
                "v20 checkpoint lost its version or training counters");
        const auto restored = std::make_unique<ModelWeights>(spec);
        require(read_checkpoint_weights(saved, spec, *restored, *saved_header), "v20 checkpoint could not reload");
        for (unsigned role = 0; role < classes; ++role)
            require(std::ranges::equal((*bank)[role], (*restored)[role]), "v20 round trip changed model weights");
    }
}

#include "mount_learning_fixture.hpp"

void neural_mounts(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto at = [&](double north) { return terrain.surface(space.from_fermi(0, north)); };
    for (const auto &profile : profiles) {
        auto backend = std::make_unique<ForcedActions>();
        auto *scripted = backend.get();
        scripted->action = mount_action;
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Frozen);
        World world(catalog, terrain, false, 4, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn(profile.base, 0, at(0));
        require(bot && world.teleport(bot, at(0)) &&
                    world.set_tactical_order(bot, at(18), 0, 0, false, TacticalOrder::Combat::Adaptive),
                "could not stage a traveling neural mount user");
        world.attach_combat_ai(&learner);
        learner.inspect_actor(bot.ref);
        if (catalog.units.at(profile.base).mount.empty()) {
            for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
                world.step();
            require(learner.inspection() && !(learner.inspection()->mask & (1U << mount_action)) &&
                        !scripted->inputs.front().observation[OwnMountAvailable] && !world.inspect(bot)->mount.traveling(),
                    "a chassis without a mount received the mount action");
            continue;
        }
        for (unsigned tick = 0; tick < 3 * decision_ticks && !world.inspect(bot)->mount.casting(); ++tick)
            world.step();
        require(world.inspect(bot)->mount.casting() && learner.last_choice(bot.ref)->intent == Intent::Mount,
                "the learned mount action did not stop and begin a native cast");
        scripted->action = 0; // Route retains its goal while the accepted cast holds position.
        const auto position = world.inspect(bot)->position;
        if (&profile == &profiles.front()) {
            scripted->busy = true;
            for (unsigned tick = 0; tick < 12; ++tick)
                world.step();
            require(world.inspect(bot)->mount.casting() && space.dist(position, world.inspect(bot)->position) < .01,
                    "late inference must leave the accepted stationary cast intact");
            scripted->busy = false;
        }
        bool saw_cast = false;
        for (unsigned tick = 0; tick < limits::mount_cast_ticks && world.inspect(bot)->mount.casting(); ++tick) {
            world.step();
            if (!scripted->inputs.empty()) {
                const auto &x = scripted->inputs.front().observation;
                saw_cast |= x[OwnMountCasting] && x[OwnMountRemaining] > 0 && x[OwnMountRemaining] <= 1 &&
                            !x[OwnMounted] && !x[OwnMountAvailable];
            }
        }
        require(saw_cast && world.inspect(bot)->mount.riding() && space.dist(position, world.inspect(bot)->position) < .5,
                "route following interrupted or moved a bot during its native mount cast");
        for (unsigned tick = 0; tick < decision_ticks; ++tick)
            world.step();
        require(scripted->inputs.front().observation[OwnMounted] &&
                    !scripted->inputs.front().observation[OwnMountCasting] &&
                    !scripted->inputs.front().observation[OwnMountRemaining],
                "mounted self state did not reach the neural inputs");
        const auto mounted_position = world.inspect(bot)->position;
        for (unsigned tick = 0; tick < 6; ++tick)
            world.step();
        require(space.dist(mounted_position, world.inspect(bot)->position) > .5,
                "a mounted neural actor did not resume its native route");
        if (&profile == &profiles.front()) {
            scripted->action = mount_action;
            for (unsigned tick = 0; tick < 2 * decision_ticks && world.inspect(bot)->mount.riding(); ++tick)
                world.step();
            require(!world.inspect(bot)->mount.traveling(), "the neural mount toggle did not manually dismount");
            for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
                world.step();
            require(!world.inspect(bot)->mount.traveling() && !scripted->inputs.front().observation[OwnMountAvailable] &&
                        world.stats().neural_mounts.unnecessary_dismounts == 1,
                    "a short dismount must block immediate retries, including in Frozen mode");
            for (unsigned tick = 0; tick < 120 && !world.inspect(bot)->mount.casting(); ++tick)
                world.step();
            require(world.inspect(bot)->mount.casting(), "walking away must rearm a learned mount request");
            scripted->action = action_for(profile, Intent::Left);
            for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
                world.step();
            require(!world.inspect(bot)->mount.traveling(), "a neural movement decision did not interrupt mounting");
            scripted->action = mount_action;
            for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
                world.step();
            require(!world.inspect(bot)->mount.traveling(), "a safe cast cancellation must also block immediate retries");
            for (unsigned tick = 0; tick < 120 && !world.inspect(bot)->mount.casting(); ++tick)
                world.step();
            require(world.inspect(bot)->mount.casting(), "a moving neural actor could not stop to remount");
            scripted->action = 0;
            for (unsigned tick = 0; tick < limits::mount_cast_ticks + decision_ticks; ++tick)
                world.step();
            require(world.inspect(bot)->mount.riding(), "the resumed neural mount cast did not finish");
        }
        scripted->action = action_for(profile, Intent::Primary);
        const auto attacks = world.stats().melee + world.stats().shots + world.stats().heals;
        for (unsigned tick = 0; tick < 2 * decision_ticks && world.inspect(bot)->mount.riding(); ++tick)
            world.step();
        if (world.inspect(bot)->mount.traveling() || world.inspect(bot)->weapon.phase != WeaponPhase::Idle ||
            attacks != world.stats().melee + world.stats().shots + world.stats().heals)
            std::cerr << "Mount attack fixture " << profile.base << " phase " << static_cast<unsigned>(world.inspect(bot)->mount.phase)
                      << " weapon " << static_cast<unsigned>(world.inspect(bot)->weapon.phase) << " choice "
                      << static_cast<unsigned>(learner.last_choice(bot.ref)->intent) << " mask " << learner.inspection()->mask << '\n';
        require(!world.inspect(bot)->mount.traveling() && world.inspect(bot)->weapon.phase == WeaponPhase::Idle &&
                    attacks == world.stats().melee + world.stats().shots + world.stats().heals,
                "neural combat input did not consume its decision as a native dismount");
        scripted->action = mount_action;
        require(world.set_relation(0, 1, -1, true) && world.damage_actor(bot, 1, 1), "could not place a neural rider in combat");
        for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
            world.step();
        require(!world.inspect(bot)->mount.traveling() && !scripted->inputs.front().observation[OwnMountAvailable] &&
                    !(learner.inspection()->mask & (1U << mount_action)),
                "neural mounting bypassed native combat admission");
        if (&profile == &profiles.front()) {
            scripted->action = 0;
            for (unsigned tick = 0; tick <= limits::combat_grace_ticks; ++tick)
                world.step();
            require(!world.inspect(bot)->combat_state.active(world.stats().ticks), "mount restriction fixture left combat");
            world.set_mount_admission([](Handle) { return false; });
            scripted->action = mount_action;
            for (unsigned tick = 0; tick < 2 * decision_ticks; ++tick)
                world.step();
            require(!world.inspect(bot)->mount.traveling() && !scripted->inputs.front().observation[OwnMountAvailable] &&
                        !(learner.inspection()->mask & (1U << mount_action)),
                    "a mode's native mount restriction did not mask the neural mount action");
        }
    }

    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    scripted->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 6, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    world.ai = false;
    const auto bot = world.spawn("core:swordsman", 0, at(0));
    const auto target = world.spawn("core:archer", 1, at(14), 0, ActorRole::Npc);
    require(bot && target && world.teleport(bot, at(0)) && world.teleport(target, at(14)) &&
                world.set_ai(target, false) && world.set_relation(0, 1, 0, true) && world.use_mount(target),
            "could not stage an observed native mount cast");
    require(world.set_tactical_order(bot, at(0), 0, 0, false, TacticalOrder::Combat::Adaptive),
            "could not hold the mount observer");
    world.ai = true;
    world.attach_combat_ai(&learner);
    const auto seen = [&] {
        const auto &contacts = world.inspect(bot)->combat_contacts;
        const auto row = std::ranges::find(contacts, target.ref, &CombatContactMemory::ref);
        return row == contacts.end() ? CombatContactMemory{} : *row;
    };
    for (unsigned tick = 0; tick < sight_refresh_ticks && !seen().last_seen; ++tick)
        world.step();
    require(seen().values[ContactMountCasting] && !seen().values[ContactMounted],
            "a visible contact's mount cast was absent from its row");
    for (unsigned tick = 0; tick < limits::mount_cast_ticks + sight_refresh_ticks; ++tick)
        world.step();
    require(seen().values[ContactMounted] && !seen().values[ContactMountCasting] &&
                world.set_relation(0, 1, -1, true),
            "a completed contact mount did not update through ordinary sight");
    const auto acquired = seen();
    require(world.teleport(target, at(78)) && world.use_mount(target), "could not dismount the hidden target");
    for (unsigned tick = 0; tick < sight_refresh_ticks + decision_ticks; ++tick)
        world.step();
    require(seen().last_seen <= acquired.last_seen && seen().values[ContactMounted] &&
                !world.inspect(target)->mount.riding(), "a hidden target leaked its live dismount");
    require(world.teleport(target, at(14)), "could not return the mount target to sight");
    for (unsigned tick = 0; tick < sight_refresh_ticks; ++tick)
        world.step();
    require(seen().last_seen > acquired.last_seen && !seen().values[ContactMounted],
            "reacquiring a contact did not refresh its dismounted state");
}

void combat_ownership(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.aim_objective = AimObjective::Combat});
    learner.mode(Mode::Frozen);
    const auto stage = [&](World &world, std::string_view role, double range) {
        world.reinforce_rate = 0;
        const auto bot = world.spawn(std::string(role), 0, point(0, 0), 0.);
        const auto enemy = world.spawn("core:archer", 1, point(0, range), 0.);
        require(bot && enemy && world.teleport(bot, point(0, 0)) && world.teleport(enemy, point(0, range)) &&
                world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
                world.set_tactical_order(bot, point(0, 0), 0, 0, true, TacticalOrder::Combat::Native),
                "could not stage a stationary combat bot");
        return std::pair{bot, enemy};
    };
    const auto choose = [&](const World &world, Handle actor, Intent intent) {
        unsigned model = 0;
        const auto *profile = learner.profile(world.inspect(actor)->base, model);
        require(profile, "fixture bot did not have a profile");
        scripted->action = is_aim_intent(intent) ? 0 : action_for(*profile, intent);
        scripted->aim = aim_score(intent);
    };
    const auto advance = [](World &world, int ticks) {
        while (ticks-- > 0)
            world.step();
    };

    {
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto [bot, enemy] = stage(world, "core:oathkeeper", 6.);
        world.attach_combat_ai(&learner);
        choose(world, bot, Intent::Route);
        advance(world, 36);
        require(learner.last_choice(bot.ref) && world.stats().judgments == 0 && world.stats().melee == 0,
                "route-only action delegated attacks to the scripted AI");
        world.suspend_combat_ai(bot, true);
        advance(world, 21);
        require(world.stats().judgments == 0, "suspending a policy restored scripted Judgment");
        world.suspend_combat_ai(bot, false);
        require(world.teleport(enemy, point(3., 6.)), "could not move the Judgment target off the ray");
        choose(world, bot, Intent::Secondary);
        const auto offset_yaw = world.inspect(bot)->yaw;
        advance(world, 24);
        require(world.stats().judgments == 0 && learner.stats().intents[static_cast<unsigned>(Intent::Secondary)] > 0 &&
                std::abs(world.inspect(bot)->yaw - offset_yaw) < .01,
                "learned Judgment acquired its own target or turned the bot");

        // Line up the live ray with the target's upper body by using policy aim actions.
        const auto *keeper = world.inspect(bot);
        const auto from = space.offset(keeper->position, 0, character_eye_height, 0);
        const auto chest = space.offset(world.inspect(enemy)->position, 0, 1.2, 0);
        const auto axes = space.frame(from);
        const auto ray = space.log(from, chest);
        const double yaw = std::atan2(space.dot(ray, axes.east), space.dot(ray, axes.north));
        const double pitch = std::asin(space.dot(ray, axes.up) / space.norm(ray));
        for (int i = 0; i < 110; ++i) {
            keeper = world.inspect(bot);
            const auto &look = *keeper->combat_look;
            const auto desired_yaw = space.transport_yaw(keeper->position, from, look.yaw);
            const auto yaw_error = std::remainder(yaw - desired_yaw, 2 * std::numbers::pi);
            const auto pitch_error = pitch - look.pitch;
            if (std::abs(yaw_error) > .07)
                choose(world, bot, yaw_error > 0 ? Intent::AimRight : Intent::AimLeft);
            else if (std::abs(pitch_error) > .06)
                choose(world, bot, pitch_error > 0 ? Intent::AimUp : Intent::AimDown);
            else
                break;
            world.step();
        }
        const auto health = world.inspect(enemy)->values.health();
        const auto mana = world.inspect(bot)->values.mana();
        choose(world, bot, Intent::Secondary);
        for (int i = 0; i < 10 && world.stats().judgments == 0; ++i)
            world.step();
        require(world.stats().judgments == 1 && world.inspect(enemy)->values.health() < health &&
                world.inspect(bot)->values.mana() < mana && world.inspect(bot)->secondary_ready_at > world.time(),
                "aimed Judgment did not resolve damage, mana and cooldown through the native cast");

        advance(world, 10);
        const auto *actor = world.inspect(bot);
        require(world.teleport(enemy, terrain.surface(space.offset(actor->position, 0, 0, 2.05, actor->yaw))),
                "could not move the archer into hammer reach");
        choose(world, bot, Intent::Route);
        advance(world, 20);
        require(world.stats().melee == 0, "the route action swung the hammer");
        choose(world, bot, Intent::Primary);
        for (int i = 0; i < 12 && world.stats().melee == 0; ++i)
            world.step();
        actor = world.inspect(bot);
        require(world.stats().melee == 1 && actor->weapon.policy_aimed && !actor->weapon.target &&
                std::abs(actor->weapon.yaw - actor->yaw) < .01,
                "learned Primary did not use the same aim for the hammer");
    }
    learner.end_world();

    {
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto [bot, enemy] = stage(world, "core:cleric", 6.);
        world.attach_combat_ai(&learner);
        require(world.teleport(enemy, point(4., 6.)), "could not move the Radiance target off the ray");
        choose(world, bot, Intent::Primary);
        const auto health = world.inspect(enemy)->values.health();
        advance(world, 31);
        require(world.stats().radiance_shots == 1 && world.inspect(enemy)->values.health() == health,
                "Radiance bent toward the off-angle target");
        choose(world, bot, Intent::Ward);
        advance(world, 15);
        require(world.stats().wards == 1 && world.inspect(bot)->ward_active(world.time()),
                "the model could not activate Ward on its own actor");
    }
    learner.end_world();

    {
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto [bot, enemy] = stage(world, "core:swordsman", 6.);
        const auto cleric = world.spawn("core:cleric", 0, point(-2.5, -2.), 0., ActorRole::Npc);
        require(cleric && world.set_ai(cleric, false) && world.use_secondary(cleric, bot),
                "could not grant Ward to the bot's raised shield fixture");
        world.attach_combat_ai(&learner);
        choose(world, bot, Intent::Guard);
        advance(world, 30);
        require(world.inspect(bot)->guard_raise >= .9 && !scripted->inputs.empty() &&
                scripted->inputs.front().observation[AbsorptionShield] > 0.f,
                "raised guard or remaining Ward did not reach the model");
        const float before = scripted->inputs.front().observation[AbsorptionShield];
        require(world.use_primary(enemy, bot), "could not shoot an arrow at the shielded bot");
        bool observed = false;
        for (int tick = 0; tick < 48 && !observed; ++tick) {
            world.step();
            if (scripted->inputs.empty())
                continue;
            const auto &x = scripted->inputs.front().observation;
            observed = x[ArrowShieldHit] > 0.f && x[AbsorptionShield] < before;
        }
        require(observed && world.inspect(bot)->arrow_shield_hit_tick,
                "the model missed a shielded arrow impact and the amount spent from Ward");
        advance(world, 12);
        require(scripted->inputs.front().observation[ArrowShieldHit] == 0.f,
                "a shield hit stayed in the observation after its feedback window");
    }
    learner.end_world();

    {
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto [bot, enemy] = stage(world, "core:infiltrator", 6.);
        require(world.set_tactical_order(bot, point(0, 0), 0, 0, true, TacticalOrder::Combat::Adaptive),
                "could not stage an adaptive Infiltrator order");
        world.attach_combat_ai(&learner);
        choose(world, bot, Intent::Route);
        advance(world, 28);
        require(!world.inspect(bot)->sneaking, "routing enabled Sneak without a decision");
        choose(world, bot, Intent::Sneak);
        for (int i = 0; i < 12 && !world.inspect(bot)->sneaking; ++i)
            world.step();
        require(world.inspect(bot)->sneaking, "the policy could not activate Sneak");
        choose(world, bot, Intent::Route);
        advance(world, 13);
        require(world.inspect(bot)->sneaking, "routing disabled the selected Sneak state");
        require(!scripted->inputs.empty(), "sneaking bot stopped generating observations");
        const auto &x = scripted->inputs.front().observation;
        const auto id = effect_identity(sneak_effect);
        require(x[PositiveEffects + EffectIdLow] == id[0] && x[PositiveEffects + EffectIdHigh] == id[1] &&
                x[PositiveEffects + EffectDuration] == -1.f && x[PositiveEffects + EffectStacks] > 0.f,
                "the Sneak toggle did not appear as an indefinite positive effect");
    }
    learner.end_world();

    for (const auto role : {"core:archer", "core:arcanist", "core:catapult"}) {
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        const auto [bot, enemy] = stage(world, role, 13.);
        world.attach_combat_ai(&learner);
        choose(world, bot, Intent::Primary);
        for (int i = 0; i < 27 && world.inspect(bot)->weapon.phase == WeaponPhase::Idle; ++i)
            world.step();
        require(world.inspect(bot)->weapon.policy_aimed && world.stats().shots == 0, "Primary did not start the learned windup");
        choose(world, bot, Intent::Route);
        advance(world, 31);
        require(world.stats().shots == 0, "a learned weapon fired without a release decision");
        choose(world, bot, Intent::Release);
        for (int i = 0; i < 9 && world.stats().shots == 0; ++i)
            world.step();
        require(world.stats().shots == 1, "learned Release did not fire the prepared weapon");
        learner.end_world();
    }
}

void cover_and_extra_abilities(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    const VisualRecipe wall{"test:cover_wall", {{.primitive = Primitive::Box, .center = {0, 1.45f, 0},
                                                .size = {.76f, 2.9f, .45f}, .solid = true}}};
    catalog.visuals.emplace(wall.id, wall);
    const std::array props{PropPlacement{wall.id, "Cover wall", point(-.9, 3), 0, 1, -1, true}};
    auto &slots = catalog.units.at("core:oathkeeper").extra_abilities;
    slots.fill("core:arcane_spell");
    catalog.units.at("core:archer").extra_abilities.fill({});
    World world(catalog, terrain, false, 12, props, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:oathkeeper", 0, point(0, 0), 0.);
    const auto enemy = world.spawn("core:archer", 1, point(0, 14), std::numbers::pi, ActorRole::Npc);
    const auto barrier = std::find_if(world.objects().begin(), world.objects().end(),
                                     [&](const auto &object) { return object.base == wall.id; });
    require(bot && enemy && barrier != world.objects().end() && world.set_ai(enemy, false) &&
            world.set_relation(0, 1, -1, true) && world.teleport(bot, point(0, 0)) &&
            world.teleport(enemy, point(0, 14)) && world.set_value(bot, Value::ManaRegen, 0.) &&
            world.set_tactical_order(bot, point(0, 0), 0., 18., true, TacticalOrder::Combat::Adaptive),
            "could not stage cover and the three extra ability slots");
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    world.attach_combat_ai(&learner);
    const auto observe = [&](auto accept) {
        const auto previous_batch = scripted->batches;
        for (int i = 0; i < 60; ++i) {
            world.step();
            if (scripted->batches > previous_batch && !scripted->inputs.empty() && accept(scripted->inputs.front().observation))
                return true;
        }
        return false;
    };
    constexpr CombatEffectId custom = 817631;
    require(world.apply_combat_effect(bot, true, {.id = custom, .stacks = 3, .data = {20., -3.}}) &&
            world.apply_healing_absorb(bot, {.expires = world.stats().ticks + 180, .stacks = 2, .data = {23., 5.},
                                             .source = enemy.ref}), "could not set native combat effects");
    scripted->action = 0;
    require(observe([](const Observation &x) {
        return x[StepLeft] && x[CoverHere] == .25f && x[CoverLeft] == .75f && x[CoverRight] == .25f;
    }), "the bot did not distinguish an open route from a reachable step behind the wall");
    const auto &x = scripted->inputs.front().observation;
    const auto buff = effect_identity(custom), debuff = effect_identity(healing_absorb_effect);
    require(x[PositiveEffects + EffectIdLow] == buff[0] && x[PositiveEffects + EffectIdHigh] == buff[1] &&
            x[PositiveEffects + EffectDuration] == -1.f && x[PositiveEffects + EffectStacks] > x[NegativeEffects + EffectStacks] &&
            x[PositiveEffects + EffectData0] > 0 && x[PositiveEffects + EffectData1] < 0 &&
            x[NegativeEffects + EffectIdLow] == debuff[0] && x[NegativeEffects + EffectIdHigh] == debuff[1] &&
            x[NegativeEffects + EffectDuration] > 0.f && x[NegativeEffects + EffectData1] > 0 &&
            x[HealingAbsorb] > 0 && x[NegativeEffects + EffectData0] == x[HealingAbsorb] && x[AbsorptionShield] == 0.f,
            "the model missed effect IDs, signed payloads, stacks, or the separate healing absorb pool");
    require(world.stats().shots == 0 && x[AbilityManaCost] > 0 && x[AbilityReach] > .3f,
            "routing fired an ability or failed to observe its cost and reach");

    const auto matches = [](const Observation &input, unsigned row, CombatEffectId effect) {
        const auto id = effect_identity(effect);
        return input[row + EffectIdLow] == id[0] && input[row + EffectIdHigh] == id[1];
    };
    for (unsigned i = 1; i <= observed_effects_per_side; ++i)
        require(world.apply_combat_effect(bot, true, {.id = custom + i}) &&
                world.apply_combat_effect(bot, false, {.id = custom + i, .source = enemy.ref}),
                "the actor did not accept effects beyond the observed slots");
    constexpr unsigned last_visible = (observed_effects_per_side - 1) * EffectFeatures;
    require(observe([&](const Observation &y) {
        return matches(y, PositiveEffects + last_visible, custom + observed_effects_per_side - 1) &&
               matches(y, NegativeEffects + last_visible, custom + observed_effects_per_side - 1);
    }), "each polarity should expose only its first ten prioritized effects");
    require(world.clear_combat_effect(bot, custom) && world.clear_combat_effect(bot, custom + 1, enemy.ref) &&
            observe([&](const Observation &y) {
                return matches(y, PositiveEffects + last_visible, custom + observed_effects_per_side) &&
                       matches(y, NegativeEffects + last_visible, custom + observed_effects_per_side);
            }), "an existing effect did not become visible when its observation slot freed up");
    require(world.combat_sight_stats().cover_reused > 0, "stationary cover probes did not reuse exact answers");

    require(world.set_prop_enabled(barrier->handle, false) &&
            observe([](const Observation &x) { return x[CoverLeft] == .25f; }),
            "removing the wall did not update the cover allowance");

    const auto mana = world.inspect(bot)->values.mana();
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot) {
        scripted->action = ability_action(slot);
        for (int tick = 0; tick < 9 && world.stats().shots == slot; ++tick)
            world.step();
        const auto *actor = world.inspect(bot);
        require(world.stats().shots == slot + 1, "the model did not fire an equipped extra ability");
        require(actor->ability_ready_at[slot] > world.time(), "the extra ability did not start its slot cooldown");
        require(actor->values.mana() == mana - 18. * (slot + 1), "the extra ability did not charge its authored mana cost");
        require(std::abs(actor->yaw) < 1e-6, "the extra ability changed the model's aim");
        require(!world.use_ability(bot, static_cast<AbilitySlot>(slot)), "an ability bypassed its native cooldown");
    }
    scripted->action = 0;
    require(observe([](const Observation &y) {
        return y[AbilityCooldown] > 0.f && y[AbilityCooldown + 1] > 0.f && y[AbilityCooldown + 2] > 0.f;
    }), "spent cooldowns did not reach the model");
    require(!world.use_ability(bot, AbilitySlot::Count) && !world.use_ability(enemy, AbilitySlot::RightBumper),
            "an invalid or unequipped ability slot fired");
    learner.end_world();
}

void requested_combat_senses(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.rolling_hills = false;
    recipe.relief = 0;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    const VisualRecipe blocker{"test:sense_gate", {{.primitive = Primitive::Box, .center = {0, 1.6f, 0},
                                                    .size = {6, 3.2f, 1}, .solid = true}}};
    catalog.visuals.emplace(blocker.id, blocker);
    const std::array props{PropPlacement{blocker.id, "Sense gate", point(0, 3), 0, 1, -1, false}};
    World world(catalog, terrain, false, 12, props, false);
    world.reinforce_rate = 0;
    const auto observer = world.spawn("core:arcanist", 0, point(0, 0), 0.);
    const auto subject = world.spawn("core:swordsman", 0, point(-3, 0), 0., ActorRole::Npc);
    const auto other = world.spawn("core:swordsman", 0, point(7, 0), 0., ActorRole::Npc);
    const auto enemy = world.spawn("core:archer", 1, point(0, 6), 0., ActorRole::Npc);
    const auto gate = std::ranges::find(world.objects(), blocker.id, &WorldObject::base);
    require(observer && subject && other && enemy && gate != world.objects().end() && world.set_ai(subject, false) &&
            world.set_ai(other, false) && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
            world.teleport(observer, point(0, 0)) && world.teleport(subject, point(-3, 0)) &&
            world.teleport(other, point(7, 0)) && world.teleport(enemy, point(0, 6)) &&
            world.set_tactical_order(observer, point(0, 0), 15., 16., true, TacticalOrder::Combat::Adaptive),
            "could not stage an active sensing fixture");
    world.set_combat_objective(observer, {point(0, 0), CombatDuty::Hold, true, 1800});
    constexpr CombatEffectId subject_buff = 827631, enemy_buff = 827632;
    require(world.mark_summoned(subject, observer) &&
            world.apply_combat_effect(subject, true, {.id = subject_buff, .stacks = 3}) &&
            world.apply_combat_effect(enemy, true, {.id = enemy_buff, .stacks = 5}),
            "could not stage known effect payloads");

    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    scripted->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    world.attach_combat_ai(&learner);
    const auto next_observation = [&] {
        const auto before = scripted->batches;
        for (unsigned i = 0; i < 2 * decision_ticks && scripted->batches == before; ++i)
            world.step();
        require(scripted->batches != before && scripted->inputs.size() == 1, "observer stopped requesting decisions");
        return scripted->inputs.front().observation;
    };
    const auto identity = [](const Observation &x) {
        RefId ref = 0;
        for (unsigned i = 0; i < 4; ++i)
            ref |= static_cast<RefId>(x[SenseId0 + i] * 65536.f) << (16 * i);
        return ref;
    };
    constexpr auto hostile_row = contact_offset(contacts_per_side);
    auto initial = next_observation();
    for (unsigned i = 0; i < sight_refresh_ticks && !initial[hostile_row + Visible]; ++i)
        initial = next_observation();
    require(initial[hostile_row + Visible] && initial[SenseStatus] == 0.f && initial[OwnFaction] == 1.f / 16 &&
            initial[contact_offset(0) + Summoned] == 1.f,
            "fixture needs a visible hostile and no unsolicited reply");

    scripted->sense_request = 1;
    require(next_observation()[contact_offset(0) + Right] < 0.f, "original actor was not in the requested slot");
    require(world.teleport(subject, point(-8, 0)) && world.teleport(other, point(3, 0)),
            "could not move the allies while keeping their slots");
    scripted->sense_request = 0;
    const auto reordered = next_observation();
    const auto effect = effect_identity(subject_buff);
    const auto summon = effect_identity(summoned_effect);
    require(reordered[contact_offset(0) + Right] < 0.f && reordered[SenseReplySlot] == 1.f / contacts_per_side &&
            reordered[SenseEffects] == 1.f && reordered[SenseStatus] == 1.f && reordered[SenseFaction] == 1.f / 16 &&
            identity(reordered) == subject.ref && reordered[SensePositiveEffects + EffectIdLow] == summon[0] &&
            reordered[SensePositiveEffects + EffectDuration] == -1.f &&
            reordered[SensePositiveEffects + EffectFeatures + EffectIdLow] == effect[0] &&
            reordered[SensePositiveEffects + EffectFeatures + EffectIdHigh] == effect[1],
            "request identity or the stable slot changed when another actor moved closer");
    require(next_observation()[SenseStatus] == 0.f, "reply leaked into an observation after the request expired");

    scripted->sense_request = 1 + contacts_per_side;
    require(next_observation()[hostile_row + Visible], "hostile was not visible at request time");
    require(world.set_prop_enabled(gate->handle, true) && !world.sees_actor(*world.inspect(observer), *world.inspect(enemy)),
            "could not hide the requested hostile behind a wall");
    scripted->sense_request = 0;
    const auto denied = next_observation();
    require(denied[SenseStatus] == -1.f && denied[SenseEffects] == 1.f && identity(denied) == enemy.ref &&
            denied[SensePositiveEffects + EffectStacks] == 0.f && denied[SenseFaction] == 0.f,
            "occluded hostile exposed live effect or faction data in the reply");

    scripted->sense_request = 1 + contact_count + contacts_per_side;
    require(world.set_prop_enabled(gate->handle, false), "could not reopen the sight line");
    auto clear = next_observation();
    for (unsigned i = 0; i < sight_refresh_ticks && clear[SenseStatus] != 1.f; ++i)
        clear = next_observation();
    require(clear[SenseCover] == 1.f && clear[SenseStatus] == 1.f && identity(clear) == enemy.ref &&
            clear[SenseFaction] == 2.f / 16 && clear[SenseHere] == .25f,
            "requested cover did not probe from the visible hostile");

    require(world.set_prop_enabled(gate->handle, true) && world.teleport(enemy, point(.8, 7)),
            "could not move the hostile behind a closed wall");
    scripted->sense_request = 0;
    const auto remembered = next_observation();
    require(remembered[SenseCover] == 1.f && remembered[SenseStatus] == .5f && identity(remembered) == enemy.ref &&
            remembered[SenseAge] > 0.f && std::abs(remembered[SenseRight] - clear[SenseRight]) < .001f &&
            std::abs(remembered[SenseForward] - clear[SenseForward]) < .001f,
            "cover request tracked current hidden position instead of the verified snapshot");
    learner.end_world();
}

class FullComplexSenseFixture final : public ForcedActions {
  public:
    explicit FullComplexSenseFixture(NetworkSize size = NetworkSize::FullComplex384) : layout_(network_layout(size)) {}
    bool submit_expanded_inference(std::span<const ModelBank> banks, std::span<const NetworkInput> input,
                                   std::span<const float>, unsigned) override {
        requested_ = sense_request;
        return submit_inference(banks, input);
    }
    Poll read_expanded_inference(std::span<float> output, std::span<float> trace) override {
        const unsigned offset = score_count + 2 * layout_.memory_words();
        std::ranges::fill(output, 0.f);
        std::ranges::fill(trace, 0.f);
        for (unsigned i = 0; i < inputs.size(); ++i) {
            auto perception = output.begin() + i * layout_.output_words() + layout_.perception_output();
            std::ranges::copy(default_search_controls, perception);
            std::fill_n(perception + search_values, observed_contact_count, 4.f);
        }
        if (requested_ < sense_actions)
            for (unsigned i = 0; i < inputs.size(); ++i)
                output[i * layout_.output_words() + offset + requested_] = 1;
        return Poll::Ready;
    }

  private:
    NetworkLayout layout_;
    unsigned requested_ = 0;
};

void terrain_requests(const fs::path &root, const Profiles &profiles, WeightSet weights) {
    auto catalog = load_catalog(root / "assets", {});
    VisualRecipe deck{.id = "test:terrain_probe_deck"};
    PartRecipe slab{};
    slab.primitive = Primitive::Box;
    slab.center = {0.f, 3.8f, 0.f};
    slab.size = {3.5f, .4f, 3.f};
    slab.solid = slab.walkable = true;
    deck.parts.push_back(slab);
    catalog.visuals.emplace(deck.id, deck);
    VisualRecipe wall{.id = "test:terrain_probe_wall"};
    auto barrier = slab;
    barrier.center = {0.f, 1.5f, 0.f};
    barrier.size = {5.f, 3.f, 1.f};
    barrier.walkable = false;
    wall.parts.push_back(barrier);
    catalog.visuals.emplace(wall.id, wall);
    MapRecipe recipe{.id = "test:terrain_probe", .radius = 56, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 16309);
    const auto point = [&](double x, double y, double z = 2.) { return terrain.space().from_fermi(x, y, z); };
    const std::array props{PropPlacement{deck.id, "Raised floor", point(0, 4)},
                           PropPlacement{wall.id, "Route obstacle", point(0, 9)}};
    auto backend = std::make_unique<FullComplexSenseFixture>(combat_model(weights).size);
    auto *fixture = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = weights});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 16, std::span<const PropPlacement>{props}, false);
    world.set_combat_battlefield("test:terrain_mode");
    world.reinforce_rate = 0;
    world.attach_combat_ai(&learner);
    const auto actor = world.spawn("core:archer", 0, point(0, 0), 0.);
    const auto enemy = world.spawn("core:swordsman", 1, point(4, 0), 0., ActorRole::Npc);
    require(actor && enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
            world.set_tactical_order(actor, point(0, 0), 20., 20., true, TacticalOrder::Combat::Adaptive),
            "could not stage the terrain query observer");
    require(world.teleport(actor, point(0, 0)) && world.teleport(enemy, point(4, 0)), "terrain query actors drifted from fixture");
    learner.inspect_actor(actor.ref);
    const auto next = [&] {
        const auto before = fixture->batches;
        for (unsigned i = 0; fixture->batches == before && i < 2 * sight_refresh_ticks; ++i)
            world.step();
        require(fixture->batches > before && fixture->inputs.size() == 1, "terrain observer did not get a decision");
        return fixture->inputs.front().observation;
    };
    const auto status = [](const Observation &row) {
        return static_cast<TerrainReply>(std::lround(row[TerrainResultStatus] * static_cast<unsigned>(TerrainReply::Count)));
    };
    const auto ask = [&](SenseKind kind, TerrainTarget target, TerrainReply expected) {
        const unsigned choice = first_terrain_request + terrain_targets *
            (static_cast<unsigned>(kind) - static_cast<unsigned>(SenseKind::Floor)) + static_cast<unsigned>(target);
        fixture->sense_request = choice;
        bool selected = false;
        for (unsigned i = 0; i < 12 && !selected; ++i) {
            next();
            if (const auto *trace = learner.inspection())
                selected = trace->request.kind == kind && trace->request.slot == target;
        }
        require(selected, "terrain request was never selected by the learner");
        fixture->sense_request = 0;
        for (unsigned i = 0; i < 30; ++i) {
            const auto row = next();
            const auto &reply = world.inspect(actor)->combat_terrain;
            if (reply && reply->request.slot == target && status(row) == expected && row[TerrainResultKind] ==
                static_cast<unsigned>(kind) - static_cast<unsigned>(SenseKind::Floor) + 1)
                return row;
        }
        throw std::runtime_error("terrain request did not produce the expected reply");
    };

    world.set_combat_objective(actor, {point(0, 4, 3.5), CombatDuty::Hold});
    const auto floors = ask(SenseKind::Floor, TerrainTarget::Objective, TerrainReply::Ready);
    require(floors[TerrainResultHasBelow] == 1 && floors[TerrainResultHasAbove] == 1 &&
            std::abs(floors[TerrainResultBelow] - 2.f / 34.f) < .002f &&
            std::abs(floors[TerrainResultAbove] - 6.f / 38.f) < .002f,
            "normal probe did not bracket the stacked floors");
    require(floors[terrain_target_offset(static_cast<unsigned>(TerrainTarget::Above)) + PointPresent] == 1 &&
            std::abs(floors[MapZ] - 2.f / 34.f) < .0001f &&
            floors[CurvatureXY] == 0 && floors[CurvatureXZ] == 0 && floors[CurvatureYZ] == 0 &&
            floors[MapId0] != floors[ModeId0], "terrain context or explicit floor target missing from the observation");
    const auto at_ground = ask(SenseKind::Floor, TerrainTarget::Ahead, TerrainReply::Ready);
    require(at_ground[TerrainResultAbove] > at_ground[TerrainResultBelow], "an exact ground match hid the deck above it");
    const auto upper = ask(SenseKind::Route, TerrainTarget::Above, TerrainReply::Unreachable);
    require(upper[TerrainResultAbove] > upper[TerrainResultBelow] && upper[TerrainResultDirect] == -1.f,
            "an unreachable upper floor silently snapped to the lower route");

    world.set_combat_objective(actor, {point(0, 9, 3), CombatDuty::Hold});
    const auto empty = ask(SenseKind::Floor, TerrainTarget::Objective, TerrainReply::NoSupport);
    require(empty[TerrainResultHasBelow] == 0 && empty[TerrainResultHasAbove] == 0, "no-support reply invented a floor");
    world.set_combat_objective(actor, {point(0, 15, 3), CombatDuty::Hold});
    const auto single = ask(SenseKind::Floor, TerrainTarget::Objective, TerrainReply::Ready);
    require(single[TerrainResultHasBelow] == 1 && single[TerrainResultHasAbove] == 0 &&
            single[TerrainResultBelow] == single[TerrainResultAbove], "single floor was not repeated with the correct side flag");
    const auto route = ask(SenseKind::Route, TerrainTarget::Objective, TerrainReply::Ready);
    require(route[TerrainResultDirect] == -1.f && route[TerrainResultLength] > 15.f / 47.f &&
            route[terrain_path_offset(0) + PointPresent] == 1 && route[terrain_path_offset(2) + PointPresent] == 1 &&
            route[terrain_path_offset(path_samples) + PointPresent] == 1 &&
            terrain.space().dist(world.inspect(actor)->position, point(0, 0)) < .1,
            "detour reply lacked route samples or changed the bot's native movement");
    const auto hits = world.stats().cpu.terrain_route_cache_hits;
    const auto repeated = ask(SenseKind::Route, TerrainTarget::Objective, TerrainReply::Ready);
    require(world.stats().cpu.terrain_route_cache_hits > hits &&
            repeated[TerrainResultLength] == route[TerrainResultLength],
            "identical terrain route repeated native pathfinding");
    const auto obstacle = std::ranges::find_if(world.objects(), [&](const auto &prop) { return prop.base == wall.id; });
    require(obstacle != world.objects().end() && world.set_prop_enabled(obstacle->handle, false),
            "could not open the route obstacle");
    const auto opened = ask(SenseKind::Route, TerrainTarget::Objective, TerrainReply::Ready);
    require(opened[TerrainResultDirect] == 1.f && opened[TerrainResultLength] < route[TerrainResultLength],
            "changed geometry reused a stale route preview");
    const auto view = ask(SenseKind::View, TerrainTarget::Right, TerrainReply::Ready);
    require(view[TerrainResultVisible] == 1 && view[TerrainResultCover] > 0, "point view did not use the observed hostile");
    learner.end_world();
}

void neutral_effect_requests(const fs::path &root, const Profiles &profiles) {

    const auto catalog = load_catalog(root / "assets", root / "user");
    MapRecipe recipe{.id = "test:neutral_sensing", .radius = 56, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 16309);
    const auto point = [&](double x, double z) { return terrain.surface(terrain.space().from_fermi(x, z)); };
    auto backend = std::make_unique<FullComplexSenseFixture>();
    auto *fixture = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::GrokfastFullComplex});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 16, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    world.attach_combat_ai(&learner);
    const auto observer = world.spawn("core:arcanist", 0, point(0, 0), 0.);
    require(observer && world.set_relation(0, 1, 0, true), "could not stage neutral diplomacy");
    learner.inspect_actor(observer.ref);
    require(world.teleport(observer, point(0, 0)) &&
            world.set_tactical_order(observer, point(0, 0), 15., 16., true, TacticalOrder::Combat::Adaptive),
            "could not hold the neutral observer at its post");
    std::array<Handle, neutral_contacts> civilians;
    for (unsigned i = 0; i < civilians.size(); ++i) {
        const auto at = point(3. + 2. * i, 0.);
        civilians[i] = world.spawn("core:swordsman", 1, at, 0., ActorRole::Npc);
        require(civilians[i] && world.set_ai(civilians[i], false) && world.teleport(civilians[i], at),
                "could not place a neutral contact");
    }
    constexpr CombatEffectId buff = 827633;
    require(world.apply_combat_effect(civilians[0], true, {.id = buff, .stacks = 3}), "could not stage a neutral's buff");
    require(world.set_relation(2, 1, -1) && world.damage_actor(civilians[0], 1, 2),
            "could not stage a combatant neutral to the observer");
    const auto next = [&] {
        const auto before = fixture->batches;
        for (unsigned i = 0; i < 2 * sight_refresh_ticks && fixture->batches == before; ++i)
            world.step();
        require(fixture->batches > before && fixture->inputs.size() == 1, "neutral contacts alone did not reach the learner");
        require(fixture->inputs.front().focus_mask == 0, "a neutral contact became an eligible combat target");
        return fixture->inputs.front().observation;
    };
    auto observation = next();
    const auto sees_all = [&] {
        for (unsigned row = 0; row < neutral_contacts; ++row)
            if (observation[contact_offset(contact_count + row) + Visible] == 0)
                return false;
        return true;
    };
    for (unsigned i = 0; i < sight_refresh_ticks && !sees_all(); ++i)
        observation = next();
    require(sees_all(), "fewer than five neutral contacts became visible");
    // Staggered admission defines the stable slot order.
    for (unsigned i = 0; i < sight_refresh_ticks; ++i)
        world.step();
    const auto *trace = learner.inspection();
    require(trace, "the neutral observer did not produce an inspection trace");
    const auto contacts = trace->contacts;
    unsigned first_slot = neutral_contacts;
    for (unsigned i = 0; i < neutral_contacts; ++i)
        if (contacts[contact_count + i] == civilians[0].ref)
            first_slot = i;
    require(first_slot < neutral_contacts && observation[contact_offset(contact_count + first_slot) + ContactCombat] >= .1f,
            "visible neutral contact did not expose its own combat duration");
    for (const auto civilian : civilians)
        require(std::ranges::find(contacts, civilian.ref) != contacts.end(), "a visible neutral missed its retained slot");
    const auto overflow = world.spawn("core:swordsman", 1, point(1, 0), 0., ActorRole::Npc);
    require(overflow && world.set_ai(overflow, false), "could not stage a closer overflow contact");
    for (unsigned i = 0; i < sight_refresh_ticks; ++i)
        world.step();
    require(learner.inspection()->contacts == contacts, "closer overflow contact displaced a retained slot");
    require(observation[LifeSeedImaginary] >= -1.f && observation[LifeSeedImaginary] < 1.f,
            "the imaginary life seed was outside its input range");
    const auto seed = observation[LifeSeedImaginary];
    fixture->sense_request = first_neutral_request + first_slot;
    require(next()[LifeSeedImaginary] == seed, "the imaginary seed changed during the same life");
    require(world.teleport(civilians[1], point(-2., 0.)),
            "could not reorder neutral contacts");
    fixture->sense_request = 0;
    observation = next();
    RefId replied = 0;
    for (unsigned i = 0; i < 4; ++i)
        replied |= static_cast<RefId>(observation[SenseId0 + i] * 65536.f) << (16 * i);
    require(observation[SenseStatus] == 1.f && observation[SenseEffects] == 1.f && observation[SenseReplyGroup] == 1.f &&
            observation[SenseReplySlot] == (first_slot + 1.f) / neutral_contacts && replied == civilians[0].ref &&
            observation[SensePositiveEffects + EffectIdLow] == effect_identity(buff)[0],
            "a neutral inspection lost its actor identity, group, current slot, or effects");
    require(next()[SenseStatus] == 0.f, "a neutral inspection reply was repeated");
}

void sight_table_and_cadence(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.rolling_hills = false;
    recipe.relief = 0;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };

    // One thick wall gives a definitive blocked row, and an upper sightline
    // with the same ground projection gives a different row.
    WorldObject wall;
    wall.position = point(0., 3.);
    wall.colliders.push_back({{0., 1.5, 0.}, {3., 1.5, 1.5}});
    wall.collision_bound = 5.;
    StructureIndex structures;
    structures.rebuild(terrain, {&wall}, true);
    SightTable table;
    const auto from = space.offset(point(.12, -2.), 0, 1.5, 0);
    const auto to = space.offset(point(.12, 8.), 0, 1.5, 0);
    const auto above_from = space.offset(from, 0, 6., 0);
    const auto above_to = space.offset(to, 0, 6., 0);
    require(!table.lookup(space, from, to, 1).blocked(), "uncompiled sight row returned an obstruction");
    table.queue(space, from, to, 1);
    table.queue(space, to, from, 1);
    table.queue(space, above_from, above_to, 1);
    table.compile(terrain, structures, 1, 1);
    table.queue(space, from, to, 1);
    table.compile(terrain, structures, 1, 2);
    const auto blocked = table.lookup(space, to, from, 1);
    require(table.compiled() == 3 && blocked.blocked() && table.lookup(space, above_to, above_from, 1).clear(),
            "volume pairs did not share reverse rows or distinguish height layers");
    const auto displaced = space.offset(above_from, .02, 0, 0);
    require(table.lookup(space, displaced, above_to, 1).clear(), "moving within a region missed a reusable sight row");
    wall.enabled = false;
    const auto changed = table.lookup(space, from, to, 2);
    require(!changed.clear() && !changed.blocked() && changed.terrain == SightCoverage::Clear,
            "geometry change invalidated the wrong sight flags");
    table.queue(space, from, to, 2);
    table.compile(terrain, structures, 2, 3);
    require(table.lookup(space, to, from, 2).clear(), "opening a wall did not rebuild its sight row");

    // Both rays fall in the same fine volume pair. Test the exact native
    // structure sample near the midpoint with and without a thin post.
    const auto eye = [&](double east, double north) { return space.from_fermi(east, north, 5.); };
    const auto clear_from = eye(.08, -2.), clear_to = eye(.08, 8.);
    const auto clips_from = eye(.30, -2.), clips_to = eye(.30, 8.);
    WorldObject post;
    post.position = eye(.30, 3.);
    post.colliders.push_back({{0., 0., 0.}, {.047, .5, .20}});
    post.collision_bound = .55;
    structures.rebuild(terrain, {&post}, true);
    const auto mid_ray = [&](h3::Vec a, h3::Vec b) { return space.exp(a, space.log(a, b) * .5); };
    require(!object_overlap(post, space, mid_ray(clear_from, clear_to), sight_probe_radius, sight_probe_height) &&
            object_overlap(post, space, mid_ray(clips_from, clips_to), sight_probe_radius, sight_probe_height),
            "thin post fixture did not distinguish nearby sightlines");
    SightTable mixed;
    mixed.queue(space, clear_from, clear_to, 1);
    mixed.compile(terrain, structures, 1, 1);
    mixed.queue(space, clear_from, clear_to, 1);
    mixed.compile(terrain, structures, 1, 2);
    const auto uncertain = mixed.lookup(space, clear_from, clear_to, 1);
    require(mixed.compiled() == 2 && uncertain.terrain == SightCoverage::Clear &&
            uncertain.structures == SightCoverage::Unknown && !uncertain.clear() && !uncertain.blocked(),
            "a thin obstruction incorrectly classified a mixed sight volume");
    const auto sibling = mixed.lookup(space, clips_to, clips_from, 1);
    require(sibling.structures == SightCoverage::Unknown && !sibling.clear() && !sibling.blocked(),
            "reversing the obstructed ray reused an unsafe visibility answer");

    const auto &height_map = catalog.maps.front();
    const Terrain relief(height_map, 8147);
    const auto &curve = relief.space();
    StructureIndex terrain_only;
    terrain_only.rebuild(relief, {}, true);
    SightTable sampled;
    unsigned open_rows = 0, solid_rows = 0;
    for (unsigned i = 0; i < 128; ++i) {
        const auto a = curve.from_fermi(-37. + (i % 16) * 4.9, -24. + (i / 16) * 7.1);
        const auto b = curve.from_fermi(-12. + (i % 7) * 4.25, 22. - (i / 16) * 4.3);
        const double lift = i % 2 ? 3.5 : -3.5;
        const auto start = curve.lift(a, relief.height(a) + lift);
        const auto end = curve.lift(b, relief.height(b) + lift);
        sampled.queue(curve, start, end, 1);
        sampled.compile(relief, terrain_only, 1, i + 1);
        const auto cached = sampled.lookup(curve, start, end, 1).terrain;
        if (cached == SightCoverage::Unknown)
            continue;
        const bool visible = cached == SightCoverage::Clear;
        open_rows += visible;
        solid_rows += !visible;
        require(relief.line_of_sight(start, end) == visible && relief.line_of_sight(end, start) == visible,
                "definitive volume table terrain verdict disagreed with native sight");
    }
    require(open_rows && solid_rows, "terrain table proof fixture did not cover clear and blocked rows");

    const VisualRecipe blocker{"test:sight_gate", {{.primitive = Primitive::Box, .center = {0, 1.6f, 0},
                                                      .size = {6, 3.2f, 1}, .solid = true}}};
    catalog.visuals.emplace(blocker.id, blocker);
    const std::array props{PropPlacement{blocker.id, "Sight gate", point(0, 3), 0, 1, -1, false}};
    World world(catalog, terrain, false, 12, props, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:arcanist", 0, point(0, 0), 0.);
    const auto enemy = world.spawn("core:archer", 1, point(0, 6), 0., ActorRole::Npc);
    const auto gate = std::find_if(world.objects().begin(), world.objects().end(),
                                  [&](const auto &object) { return object.base == blocker.id; });
    require(bot && enemy && gate != world.objects().end() && world.set_ai(enemy, false) &&
            world.set_relation(0, 1, -1, true) && world.teleport(bot, point(0, 0)) &&
            world.teleport(enemy, point(0, 6)) &&
            world.set_tactical_order(bot, point(0, 0), 10., 15., true, TacticalOrder::Combat::Adaptive),
            "could not stage combat sight cadence");
    world.set_combat_objective(bot, {point(0, 0), CombatDuty::Hold, true, 1800});
    auto backend = std::make_unique<ForcedActions>();
    backend->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    world.attach_combat_ai(&learner);
    const auto seen = [&] {
        const auto &contacts = world.inspect(bot)->combat_contacts;
        const auto found = std::ranges::find(contacts, enemy.ref, &CombatContactMemory::ref);
        return found == contacts.end() ? CombatContactMemory{} : *found;
    };
    for (unsigned i = 0; i < sight_refresh_ticks && !seen().last_seen; ++i)
        world.step();
    const auto acquired = seen();
    require(acquired.last_seen && world.combat_sight_stats().refreshes == 1 && world.sees_actor(*world.inspect(bot), *world.inspect(enemy)),
            "first sight did not acquire in its staggered window");
    require(world.set_prop_enabled(gate->handle, true) && !world.sees_actor(*world.inspect(bot), *world.inspect(enemy)) &&
            world.damage_actor(enemy, 10., -1), "could not close the sight gate and change the target health");
    while (world.stats().ticks < acquired.last_seen + decision_ticks)
        world.step();
    const auto during = seen();
    require(during.last_seen == acquired.last_seen && during.seen_health == acquired.seen_health,
            "geometry invalidation leaked live enemy values through closed cover");
    while (world.stats().ticks < acquired.last_seen + sight_refresh_ticks)
        world.step();
    const auto lost = seen();
    require(world.combat_sight_stats().peak_refreshes_per_tick <= sight_refresh_budget && lost.last_seen < world.stats().ticks &&
                lost.values[ContactCombat] < 0.f && world.damage_actor(enemy, 10., 0),
            "closed sight gate did not take effect at the one-second refresh");
    for (unsigned i = 0; i < decision_ticks; ++i)
        world.step();
    require(seen().last_seen == lost.last_seen && seen().seen_health == lost.seen_health &&
                seen().values[ContactCombat] == lost.values[ContactCombat],
            "hidden contact received new enemy values");
    require(world.set_prop_enabled(gate->handle, false), "could not reopen the sight gate");
    for (unsigned i = 0; i < sight_refresh_ticks && seen().last_seen == lost.last_seen; ++i)
        world.step();
    require(seen().last_seen > lost.last_seen && seen().seen_health < lost.seen_health &&
                seen().values[ContactCombat] >= .1f,
            "contact did not regain live values on reacquisition");
}

void perception_and_aim(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    auto backend = std::make_unique<ForcedActions>();
    auto *scripted = backend.get();
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Learn);
    World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    // Keep this aim/rune fixture's exploratory action set independent of
    // travel casts. Native neural mounting has its own integration coverage.
    world.set_mount_admission([](Handle) { return false; });
    world.attach_combat_ai(&learner);
    const auto mage = world.spawn("core:arcanist", 0, point(0, 0), 0.);
    const auto npc = world.spawn("core:archer", 1, point(1, 6), 3.14, ActorRole::Npc);
    const auto human = world.spawn("core:cleric", 0, point(3, 1), 0.);
    const auto ally = world.spawn("core:swordsman", 0, point(-3, 1), 0.);
    require(mage && npc && human && ally && world.possess(human) && world.set_relation(0, 1, -1, true),
            "could not stage NPC, player and field bot");
    require(world.set_tactical_order(mage, point(0, 0), 10., 15., true, TacticalOrder::Combat::Adaptive, {}, true) &&
            world.set_tactical_order(npc, point(1, 6), 1., 1., true) &&
            world.set_tactical_order(ally, point(-3, 1), 1., 1., true) &&
            world.set_value(npc, Value::MaxHealth, 310), "could not set observation fixture");
    const auto turn_npc = [&](double offset) {
        require(world.possess(npc), "could not turn the observation fixture actor");
        for (int i = 0; i < 24; ++i) {
            const auto enemy_position = world.inspect(npc)->position;
            const auto toward_bot = space.log(enemy_position, world.inspect(mage)->position);
            const auto frame = space.frame(enemy_position);
            const double heading = std::atan2(space.dot(toward_bot, frame.east), space.dot(toward_bot, frame.north));
            world.player_intent({.facing_yaw = heading + offset, .facing = true});
            world.step();
        }
        require(world.possess(human) && world.set_ai(npc, false), "could not freeze the fixture's new heading");
    };
    world.set_combat_objective(mage, {point(0, 0), CombatDuty::Hold, true, 1800});
    unsigned model = 0;
    const auto &profile = *learner.profile("core:arcanist", model);
    const auto observe = [&](auto accept) {
        for (int i = 0; i < 60; ++i) {
            world.step();
            for (const auto &sample : scripted->inputs)
                if (sample.model == model && accept(sample.observation))
                    return true;
        }
        return false;
    };
    scripted->action = 0;
    const unsigned enemy_row = contact_offset(contacts_per_side);
    require(observe([&](const Observation &x) {
        const auto *foe = x.data() + enemy_row;
        bool saw_human = false, saw_ally = false;
        for (unsigned c = 0; c < contacts_per_side; ++c) {
            const auto *row = x.data() + contact_offset(c);
            saw_human |= row[Human] && row[Healer];
            saw_ally |= row[FieldBot] && row[Melee];
        }
        return saw_human && saw_ally && foe[Npc] && foe[Visible] && foe[HealthCapacity] > foe[CurrentHealth] &&
               x[ObjectiveHold] && x[ObjectiveContested];
    }), "observation lacked actor identity, max health, or objective");
    require(!learner.last_choice(npc.ref), "NPC received a combat learner decision");

    for (const double side : {1., -1.}) {
        turn_npc(-side * std::numbers::pi / 3.);
        std::array<float, 6> facing{};
        const bool matched = observe([&](const Observation &x) {
            const auto *row = x.data() + enemy_row;
            facing = {row[Visible], row[CurrentTarget], row[Facing], row[FacingSide], x[EnemyFacing], x[EnemyFacingSide]};
            const float horizontal = std::hypot(row[Facing], row[FacingSide]);
            return row[Visible] && row[CurrentTarget] && horizontal > .1 &&
                   std::abs(row[Facing] / horizontal - .5) < .02 &&
                   std::abs(row[FacingSide] / horizontal - side * std::sqrt(.75)) < .02 &&
                   std::abs(x[EnemyFacing] - .5) < .02 &&
                   std::abs(x[EnemyFacingSide] - side * std::sqrt(.75)) < .02;
        });
        if (!matched) {
            std::cerr << "Facing inputs for side " << side << ":";
            for (const float value : facing)
                std::cerr << ' ' << value;
            std::cerr << '\n';
        }
        require(matched, "opposite sides of the target did not get opposite facing inputs");
    }

    const auto &contacts = world.inspect(mage)->combat_contacts;
    const auto found = std::find_if(contacts.begin(), contacts.end(), [&](const auto &row) { return row.ref == npc.ref; });
    require(found != contacts.end(), "failed to sample the original enemy");
    const auto last_position = found->point;
    const auto last_health = found->values[CurrentHealth];
    const auto last_combat = found->values[ContactCombat];
    const auto last_right = found->facing_right;
    const auto origin = world.inspect(mage)->position;
    std::optional<h3::Vec> hidden;
    for (unsigned i = 0; i < 24 && !hidden; ++i) {
        const auto trial = terrain.surface(space.offset(origin, 0, 0, 72., i * .2617993878));
        if (space.dist(space.ground(origin), space.ground(trial)) > 66. && world.position_clear(trial, catalog.units.at("core:archer").radius))
            hidden = trial;
    }
    require(hidden && world.teleport(npc, *hidden) && world.set_ai(npc, false) && world.damage_actor(npc, 12., 0),
            "could not move the contact out of range");
    std::array<float, 7> observed{};
    const bool remembered = observe([&](const Observation &x) {
        const auto *row = x.data() + enemy_row;
        const auto *caster = world.inspect(mage);
        const auto frame = space.frame(caster->position, caster->yaw);
        const auto ray = space.log(caster->position, last_position);
        const auto remembered_direction = space.log(last_position, caster->position);
        const auto remembered_side = space.dot(last_right, remembered_direction) / space.norm(remembered_direction);
        const std::array expected{space.dot(ray, frame.east) / 45., space.dot(ray, frame.up) / 45.,
                                  space.dot(ray, frame.north) / 45.};
        observed = {row[Present], row[Visible], row[SightingAge], row[CurrentHealth], row[Right] - float(expected[0]),
                    row[Up] - float(expected[1]), row[Forward] - float(expected[2])};
        return row[Present] && !row[Visible] && row[SightingAge] > 0 &&
               std::abs(row[CurrentHealth] - last_health) < 1e-5 &&
               row[ContactCombat] == last_combat &&
               std::abs(row[FacingSide] - remembered_side) < .012 &&
               std::equal(expected.begin(), expected.end(), row + Right,
                          [](double a, float b) { return std::abs(a - b) < .012; });
    });
    if (!remembered) {
        std::cerr << "Expected health " << last_health << ", observed";
        for (const float value : observed)
            std::cerr << ' ' << value;
        std::cerr << '\n';
    }
    require(remembered, "unseen contact did not retain its last position, health, heading and combat duration");
    require(world.teleport(npc, point(1, 6)), "could not return the contact to sight");
    require(observe([&](const Observation &x) {
        const auto *row = x.data() + enemy_row;
        return row[Visible] && row[CurrentHealth] < last_health && row[ContactCombat] >= .1f && row[TrackAge] > 0;
    }), "returning contact did not refresh its state");
    learner.mode(Mode::Frozen);
    require(world.set_value(mage, Value::ManaRegen, 0.), "could not isolate rune mana spending");
    const double mana = world.inspect(mage)->values.mana();
    scripted->action = action_for(profile, Intent::Rune);
    require(observe([](const Observation &x) { return x[RuneHoldRemaining] > 0; }) && world.runes().empty() &&
            world.inspect(mage)->values.mana() == mana, "holding a rune cast it or spent mana");
    const auto aim_changes = learner.stats().aim_changes;
    scripted->action = 0;
    scripted->aim = aim_score(Intent::AimDown);
    require(observe([](const Observation &x) { return x[RuneHoldRemaining] > 0 && x[AimPitch] < -.15f && x[AimFits]; }) &&
            world.runes().empty(), "bot could not adjust the held rune's aim without casting it");
    scripted->action = action_for(profile, Intent::Release);
    scripted->aim = hold_aim;
    require(observe([&](const Observation &) {
                return std::any_of(world.runes().begin(), world.runes().end(),
                                   [&](const auto &rune) { return rune.caster == mage.ref; });
            }) &&
            learner.stats().aim_changes > aim_changes && learner.stats().aimed_attacks && world.runes().front().instance &&
            world.inspect(mage)->values.mana() == mana - rune_mana && world.inspect(mage)->combat_rune_hold_until == 0,
            "release did not place exactly one native rune at the current aim and pay its cost");
    learner.mode(Mode::Off);
    world.attach_combat_ai(nullptr);
    const auto decisions = learner.stats().decisions[model];
    for (unsigned i = 0; i < 12; ++i)
        world.step();
    require(!world.inspect(mage)->combat_look && learner.stats().decisions[model] == decisions,
            "Off retained a learned look or continued taking decisions");
}

void ground_effect_perception(const fs::path &root, const Profiles &profiles) {
    auto catalog = load_catalog(root / "assets", root / "user");
    auto recipe = catalog.maps.front();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto point = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    const VisualRecipe wall{"test:ground_wall", {{.primitive = Primitive::Box, .center = {0, 1.5f, 0},
                                                .size = {2.f, 3.f, .5f}, .solid = true}}};
    catalog.visuals.emplace(wall.id, wall);
    const std::array props{
        PropPlacement{"core:effect", "Team supply", point(0, 4.5), 0., 1., 0, true, {GroundEffectType::Swiftness, 1.55}},
        PropPlacement{wall.id, "Sight blocker", point(0, 2.7)}};
    auto backend = std::make_unique<ForcedActions>();
    backend->action = 0;
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 15, props, false);
    world.reinforce_rate = 0;
    const auto observer = world.spawn("core:swordsman", 0, point(0, 0), 0.);
    const auto caster = world.spawn("core:arcanist", 1, point(-8, 6), 0., ActorRole::Npc);
    const auto lure = world.spawn("core:swordsman", 0, point(-4, 5), 0., ActorRole::Npc);
    require(observer && caster && lure && world.set_ai(caster, false) && world.set_ai(lure, false) &&
            world.teleport(observer, point(0, 0)) && world.teleport(caster, point(-8, 6)) && world.teleport(lure, point(-4, 5)) &&
            world.set_tactical_order(observer, point(0, 0), 4., 8., true, TacticalOrder::Combat::Adaptive) &&
            world.set_relation(0, 1, 0) && world.set_relation(1, 0, -1) && world.use_secondary(caster, lure) && world.kill(lure) &&
            world.runes().size() == 1, "could not stage a hostile ground rune without an enemy contact");
    const auto rune = world.runes().front();
    const auto supply = world.objects()[0].handle;
    const auto original_supply = world.objects()[0].ground_effect_instance;
    const auto wall_handle = world.objects()[1].handle;
    world.attach_combat_ai(&learner);
    learner.inspect_actor(observer.ref);
    const auto observe = [&](auto accept) {
        const auto past = learner.inspection() ? learner.inspection()->tick : 0;
        for (int i = 0; i < 18; ++i) {
            world.step();
            if (const auto *trace = learner.inspection(); trace && trace->tick > past && accept(trace->input.observation))
                return true;
        }
        return false;
    };
    const auto row = [](const Observation &x, unsigned slot) { return x.data() + ground_effect_offset(slot); };
    const auto id = [](const float *entry) { return ground_effect_id(std::span<const float, 4>{entry, 4}); };
    require(rune.instance && original_supply && rune.instance != original_supply && observe([&](const Observation &x) {
        const auto *first = row(x, 0);
        return id(first) == rune.instance && first[GroundType] == ground_type_value(GroundEffectType::Rune) &&
               first[GroundFaction] == 2.f / 16.f && first[GroundRelation] == -1.f && first[GroundRight] < -.1f &&
               first[GroundForward] > .1f && first[GroundArmDelay] > 0 && first[GroundRemaining] > .9f &&
               first[GroundTriggerRadius] == rune_trigger_radius / 8.f && first[GroundEffectRadius] == rune_blast_radius / 8.f &&
               first[GroundDamage] > 0 && x[26] == 0 && row(x, 1)[GroundType] == 0;
    }), "the model missed a hostile rune or saw the pickup through a solid wall");
    require(world.set_prop_enabled(wall_handle, false) && observe([&](const Observation &x) {
        const auto *first = row(x, 0);
        return id(first) == original_supply && first[GroundType] == ground_type_value(GroundEffectType::Swiftness) &&
               first[GroundFaction] == 1.f / 16.f && first[GroundRelation] == 1.f && first[GroundRemaining] == -1.f &&
               first[GroundDamage] == 0 && id(row(x, 1)) == rune.instance;
    }), "an allied pickup did not appear or the rune changed identity when its slot changed");
    require(world.set_prop_enabled(supply, false) && observe([&](const Observation &x) {
        return id(row(x, 0)) == rune.instance && row(x, 1)[GroundType] == 0;
    }), "a consumed pickup remained visible");
    require(world.set_prop_faction(supply, -1) && world.set_prop_enabled(supply, true) && observe([&](const Observation &x) {
        const auto *first = row(x, 0);
        return id(first) && id(first) != original_supply && first[GroundFaction] == 0 && first[GroundRelation] == 0;
    }), "a respawned neutral pickup reused the previous instance ID or faction");

    for (int tick = 0; tick < 108; ++tick)
        world.step();
    require(world.set_relation(1, 0, 1) && observe([&](const Observation &x) {
        const auto *r = row(x, 1);
        return id(r) == rune.instance && r[GroundRelation] == 1 && r[GroundArmDelay] == 0;
    }), "an armed rune did not preserve its ID when diplomacy changed");
    const auto second_lure = world.spawn("core:swordsman", 0, point(-5, 7), 0., ActorRole::Npc);
    require(second_lure && world.set_ai(second_lure, false) && world.teleport(second_lure, point(-5, 7)) &&
            world.set_relation(1, 0, -1) && world.use_secondary(caster, second_lure) && world.kill(second_lure) &&
            world.runes().size() == 1 && world.runes().front().instance != rune.instance &&
            observe([&](const Observation &x) { return id(row(x, 1)) == world.runes().front().instance; }),
            "a recast rune did not get a new ground instance identity");

    constexpr GroundEffectId wide_id = 0xf123456789abcdefULL;
    static_assert(ground_effect_id(ground_effect_identity(wide_id)) == wide_id);
}

#ifdef CURVED_TEST_COMBAT_GPU
template <typename Read>
void wait_result(Read read) {
    for (int tries = 0; tries < 2500; ++tries) {
        const auto result = read();
        if (result == Poll::Ready)
            return;
        require(result == Poll::Busy, "GPU readback failed");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("GPU readback timed out");
}

void gpu_sight_parity(Compute &gpu, const fs::path &root) {
    if (!gpu.sight_available())
        throw std::runtime_error("DirectCompute sight unavailable: " + std::string(gpu.sight_error()));
    const auto catalog = load_catalog(root / "assets", root / "user");
    for (int map = 0; map < 3; ++map) {
        Terrain terrain(catalog.maps[map], 8147);
        const auto &space = terrain.space();
        const auto grid = terrain.sight_bounds();
        require(grid.side > 0, "procedural map did not publish GPU sight bounds");
        std::vector<SightRay> rays;
        std::vector<bool> exact;
        auto append = [&](h3::Vec from, h3::Vec to) {
            if (const auto ray = sight_ray(space, grid, from, to, space.dist(from, to))) {
                rays.push_back(*ray);
                exact.push_back(terrain.line_of_sight(from, to));
            }
        };
        for (int n = -12; n <= 12; ++n)
            for (int e = -12; e <= 12; ++e) {
                const auto from = terrain.surface(space.from_fermi(e * 5., n * 5.));
                const auto to = terrain.surface(space.from_fermi(e * 5. + 21., n * 5. - 11.));
                for (double height : {-.45, .03, .75, 1.55, 3., 12.})
                    append(space.offset(from, 0, height, 0), space.offset(to, 0, height - .32, 0));
            }
        for (std::size_t home = 0; home < terrain.homes().size(); ++home) {
            const auto keep = terrain.keep_position(static_cast<int>(home));
            for (double height : {-2., -.9, 0., .05, 1.55, 8.})
                for (double distance : {1.01, 3., 15., 31.})
                    append(space.offset(keep, -distance * .5, height, -.3),
                           space.offset(keep, distance * .5, height, .3));
        }
        unsigned clear = 0, blocked = 0, uncertain = 0;
        std::vector<SightVerdict> output(rays.size());
        require(gpu.submit_sight({static_cast<unsigned>(map + 1), 1, grid, {}}, rays), "GPU sight submission failed");
        wait_result([&] { return gpu.read_sight(output); });
        for (std::size_t i = 0; i < rays.size(); ++i) {
            const auto verdict = output[i];
            require(verdict == SightVerdict::Clear || verdict == SightVerdict::Blocked || verdict == SightVerdict::Uncertain,
                    "unexpected GPU terrain result in a scene with no structures");
            require(verdict == SightVerdict::Uncertain || (verdict == SightVerdict::Clear) == exact[i],
                    "GPU terrain bound contradicted native sight");
            clear += verdict == SightVerdict::Clear;
            blocked += verdict == SightVerdict::Blocked;
            uncertain += verdict == SightVerdict::Uncertain;
        }
        require(clear > 100 && uncertain > 50 && (terrain.recipe().crypt || blocked > 100),
                "GPU sight fixture missed clear, blocked, or uncertain samples");
        const std::array node{SightNode{{-1, 1, -1, 1}, -1}};
        const auto found = std::find(output.begin(), output.end(), SightVerdict::Clear);
        const auto ray = std::span(rays).subspan(static_cast<std::size_t>(found - output.begin()), 1);
        require(gpu.submit_sight({static_cast<unsigned>(map + 1), 2, grid, node}, ray), "GPU structure refresh failed");
        wait_result([&] { return gpu.read_sight(std::span(output).first(1)); });
        require(output.front() == SightVerdict::TerrainClear, "GPU ignored a possible structure in the new revision");
        require(gpu.submit_sight({static_cast<unsigned>(map + 1), 3, grid, {}}, ray), "GPU empty structure refresh failed");
        wait_result([&] { return gpu.read_sight(std::span(output).first(1)); });
        require(output.front() == SightVerdict::Clear, "GPU retained a collider from the old revision");
        std::cout << "Sight " << terrain.recipe().id << " clear=" << clear << " blocked=" << blocked
                  << " uncertain=" << uncertain << '\n';
    }
}

int gpu_parity(bool required, const fs::path &root) {
    std::string error;
    auto gpu = make_combat_gpu(error, true, NetworkSize::Compact, false);
    if (!gpu) {
        std::cerr << error << '\n';
        return required ? 1 : 77;
    }
    auto weights = std::make_unique<Models>();
    std::array<NetworkInput, classes> inputs{};
    std::array<NetworkOutput, classes> outputs{};
    for (unsigned i = 0; i < inputs.size(); ++i) {
        (*weights)[i] = initial_weights(871 + i);
        (*weights)[i][focus_offset + (2 + HealthFraction) * (width + 1) + width] = .2f;
        (*weights)[i][focus_offset + (2 + ContactCombat) * (width + 1) + width] = .3f;
        for (unsigned row = 0; row < width; ++row)
            for (unsigned column = contact_context_offset; column < encoded_features; ++column)
                (*weights)[i][row * (encoded_features + 1) + column] = .08f * std::sin(float(row + column));
        inputs[i].model = i;
        inputs[i].focus_mask = i ? 1U | (1U << 1) | (1U << 4) : 0U;
        for (unsigned f = 0; f < features; ++f)
            inputs[i].observation[f] = std::sin(.013f * static_cast<float>(f + i * 81));
        for (unsigned c = 0; c < contact_count; ++c)
            inputs[i].observation[contact_offset(c) + Present] = (c + i) % 3 != 0;
        for (const unsigned c : {contacts_per_side, contacts_per_side + 1}) {
            auto *contact = inputs[i].observation.data() + contact_offset(c);
            contact[Present] = contact[Visible] = 1.f;
            contact[CurrentTarget] = c == contacts_per_side;
        }
        inputs[i].observation[PositiveEffects + EffectStacks] = .25f;
        inputs[i].observation[NegativeEffects + EffectStacks] = .25f;
        inputs[i].observation[SensePositiveEffects + EffectStacks] = .25f;
        inputs[i].observation[SenseNegativeEffects + EffectStacks] = .25f;
        inputs[i].memory.hidden.fill(.1f);
        inputs[i].memory.cell.fill(-.15f);
    }
    auto frozen = std::make_unique<Models>(*weights);
    (*frozen)[1] = initial_weights(41);
    inputs[1].model += classes;
    const std::array banks{ModelBank{weights.get(), 2}, ModelBank{frozen.get(), 1}};
    require(gpu->submit_inference(banks, inputs), "GPU inference submission failed");
    wait_result([&] { return gpu->read_inference(outputs); });
    float max_forward = 0, max_training = 0;
    for (unsigned i = 0; i < inputs.size(); ++i) {
        const auto cpu = infer(i == 1 ? (*frozen)[i] : (*weights)[i], inputs[i]);
        const auto compare = [&](auto &a, auto &b) {
            for (unsigned j = 0; j < a.size(); ++j) {
                require(std::isfinite(b[j]), "GPU inference produced a non-finite result");
                max_forward = std::max(max_forward, std::abs(a[j] - b[j]));
            }
        };
        compare(cpu.scores, outputs[i].scores);
        compare(cpu.sense_scores, outputs[i].sense_scores);
        compare(cpu.focus_scores, outputs[i].focus_scores);
        compare(cpu.memory.hidden, outputs[i].memory.hidden);
        compare(cpu.memory.cell, outputs[i].memory.cell);
        compare(cpu.search, outputs[i].search);
        compare(cpu.retention, outputs[i].retention);
    }
    const auto batch = training_fixture();
    for (unsigned b = 0; b < batch->size(); ++b)
        for (unsigned t = burn_in; t < sequence_steps; ++t) {
            auto &step = (*batch)[b][t];
            step.aim_objective = static_cast<AimObjective>((b + t) % 3);
            step.aim_targets = geometric_aim_scores(.07f * (static_cast<float>(t) - 9.f), -.02f);
            step.perception_active = (b + t) % 3 == 0 ? 3U : 0U;
            step.search_action = default_search_controls;
            step.search_action[1] = .03f;
            step.release_mask = 1U << contacts_per_side;
            std::array<float, observed_contact_count> keep;
            keep.fill(4.f);
            step.perception_log_probability = perception_log_probability(default_search_controls, keep,
                step.search_action, step.release_mask, step.observation);
        }
    const auto expected = train((*weights)[1], (*weights)[2], *batch);
    Weights actual;
    require(!gpu->submit_training((*weights)[1], (*weights)[2], *batch), "Inference-only GPU accepted training");
    gpu->prepare_training();
    require(gpu->submit_training((*weights)[1], (*weights)[2], *batch), "GPU training submission failed");
    wait_result([&] { return gpu->read_training(actual); });
    bool updated_seed = false, updated_combat = false;
    for (unsigned row = 0; row < width; ++row) {
        const auto seed_weight = row * (encoded_features + 1) + compact_layout.life_seed_column();
        const auto combat_weight = row * (encoded_features + 1) + compact_layout.combat_column();
        updated_seed |= actual[seed_weight] != (*weights)[1][seed_weight];
        updated_combat |= actual[combat_weight] != (*weights)[1][combat_weight];
    }
    const auto contact_focus = std::span(actual).subspan(focus_offset + (2 + ContactCombat) * (width + 1), width + 1);
    const auto old_focus = std::span((*weights)[1]).subspan(focus_offset + (2 + ContactCombat) * (width + 1), width + 1);
    require(updated_seed && updated_combat && !std::ranges::equal(contact_focus, old_focus),
            "compact GPU replay did not train the actor and contact inputs");
    for (unsigned i = 0; i < parameters; ++i) {
        require(std::isfinite(actual[i]), "GPU training produced a non-finite weight");
        max_training = std::max(max_training, std::abs(actual[i] - expected[i]));
    }
    std::cout << gpu->device() << '\n' << "Max inference difference " << max_forward
              << ", max training difference " << max_training << '\n';
    require(max_forward < 2e-5f && max_training < 2e-6f, "GPU did not match the CPU reference");

    const auto cpu_average = std::make_unique<std::optional<Weights>>();
    const auto gpu_average = std::make_unique<Weights>();
    const auto scratch = std::make_unique<TrainingScratch>();
    float max_filtered_weight = 0.f, max_average = 0.f;
    for (unsigned iteration = 0; iteration < 2; ++iteration) {
        require(train_cpu_batch((*weights)[1], (*weights)[2], *batch, *scratch, 1.f, cpu_average.get()),
                "CPU Grokfast reference rejected a training batch");
        require(gpu->submit_grokfast_training((*weights)[1], (*weights)[2], *batch,
                                              iteration ? gpu_average.get() : nullptr),
                "GPU Grokfast training submission failed");
        wait_result([&] { return gpu->read_grokfast_training(actual, *gpu_average); });
        for (unsigned i = 0; i < parameters; ++i) {
            require(std::isfinite(actual[i]) && std::isfinite((*gpu_average)[i]),
                    "GPU Grokfast produced a non-finite update");
            max_filtered_weight = std::max(max_filtered_weight, std::abs(actual[i] - scratch->candidate[i]));
            max_average = std::max(max_average, std::abs((*gpu_average)[i] - cpu_average->value()[i]));
        }
        for (auto &sequence : *batch)
            for (auto &sample : sequence)
                sample.reward = -sample.reward;
    }
    std::cout << "Max Grokfast weight difference " << max_filtered_weight
              << ", moving-average difference " << max_average << '\n';
    require(max_filtered_weight < 2e-6f && max_average < 3e-5f,
            "GPU Grokfast weights or retained gradient differed from the CPU reference");
    gpu_sight_parity(*gpu, root);
    return 0;
}

int gpu_wide_parity(WeightSet model) {
    const auto &spec = combat_model(model);
    const auto &layout = network_layout(spec.size);
    std::string error;
    auto gpu = make_combat_gpu(error, false, spec.size);
    if (!gpu) {
        std::cerr << error << '\n';
        // An unsupported device can skip the legacy GPU test. A selected
        // wide shader failing to compile or allocate is a regression.
        return error == "Direct3D 11 hardware device unavailable" ? 77 : 1;
    }
    std::cout << gpu->device() << '\n';
    constexpr unsigned decisions = 8;
    const unsigned cells = layout.memory_width, state_width = 2 * cells;
    const unsigned output_width = layout.output_words();
    auto bank = std::make_unique<ModelWeights>(spec);
    for (unsigned role = 0; role < 2; ++role) {
        auto row = (*bank)[role];
        initialize_cpu_weights(spec.size, row, 45281 + role);
        for (unsigned i = 0; i < layout.width; ++i)
            row[i * (layout.encoded_features + 1) + layout.life_seed_column()] = .07f * std::sin(float(i + role));
        for (unsigned p = layout.base_parameters; p < row.size(); ++p)
            row[p] = .046f * std::sin(.39f * p);
    }
    std::array banks{ModelBank{.revision = 1, .expanded = bank.get()}};
    auto replay = training_fixture();
    std::vector<NetworkInput> input(decisions);
    std::vector<float> state(decisions * state_width), output(decisions * output_width);
    for (unsigned i = 0; i < decisions; ++i) {
        input[i] = {(*replay)[i][burn_in].observation, {}, i % 2, 7};
        auto *contact = input[i].observation.data() + contact_offset(contacts_per_side);
        contact[Present] = contact[Visible] = 1;
        contact[Forward] = .36f;
        contact[Right] = (i & 1u) ? -.25f : .25f;
        contact[VelocityForward] = .12f;
        contact[VelocityRight] = .18f;
        for (unsigned j = 0; j < state_width; ++j)
            state[i * state_width + j] = .12f * std::sin(.23f * (i + j));
    }
    const auto close = [](auto actual, auto expected, float threshold) {
        return std::ranges::equal(actual, expected, [threshold](float a, float b) {
            return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= threshold;
        });
    };
    const auto check_inference = [&] {
        require(gpu->submit_expanded_inference(banks, input, state), "Wide GPU inference submission failed");
        wait_result([&] { return gpu->read_expanded_inference(output); });
        for (unsigned i = 0; i < decisions; ++i) {
            auto memory = std::span(state).subspan(i * state_width, state_width);
            const auto expected = infer_cpu_network(spec.size, (*bank)[input[i].model], input[i], memory.first(cells), memory.last(cells));
            const auto gpu_row = std::span(output).subspan(i * output_width, output_width);
            require(close(gpu_row.first(score_count), expected.scores, 1e-4f) &&
                    close(gpu_row.subspan(score_count, state_width), memory, 1e-4f) &&
                    close(gpu_row.subspan(score_count + state_width, sense_actions), expected.sense_scores, 1e-4f) &&
                    close(gpu_row.subspan(score_count + state_width + sense_actions, focus_actions), expected.focus_scores, 1e-4f) &&
                    close(gpu_row.subspan(layout.perception_output(), search_values), expected.search, 1e-4f) &&
                    close(gpu_row.last(observed_contact_count), expected.retention, 1e-4f), "Wide GPU recurrent inference differed from CPU");
        }
    };
    check_inference();

    const auto weights = (*bank)[0], target = (*bank)[1];
    std::vector<float> average(weights.size(), .0004f), cpu_average = average, gpu_average(weights.size());
    for (unsigned row = 0; row < layout.width; ++row)
        for (unsigned column : {layout.life_seed_column(), layout.combat_column()}) {
            const auto weight = row * (layout.encoded_features + 1) + column;
            average[weight] = cpu_average[weight] = 0.f;
        }
    std::vector<float> gradient(weights.size()), candidate(weights.size()), gpu_candidate(weights.size());
    auto workers = std::make_unique<CpuTrainingWorkers>();
    require(train_cpu_network(spec.size, weights, target, *replay, gradient, candidate, .35f, &cpu_average, workers.get()),
            "CPU reference rejected the wide replay update");
    require(gpu->submit_expanded_training(weights, target, *replay, .35f, true, average), "Wide GPU replay submission failed");
    wait_result([&] { return gpu->read_expanded_training(gpu_candidate, gpu_average); });
    require(close(gpu_candidate, candidate, 2e-6f) && close(gpu_average, cpu_average, 5e-5f),
            "Wide GPU Grokfast update differed from CPU");
    bool updated_seed = false, updated_combat = false;
    for (unsigned row = 0; row < layout.width; ++row) {
        const auto seed_weight = row * (layout.encoded_features + 1) + layout.life_seed_column();
        const auto combat_weight = row * (layout.encoded_features + 1) + layout.combat_column();
        updated_seed |= gpu_average[seed_weight] != 0.f;
        updated_combat |= gpu_average[combat_weight] != 0.f;
    }
    require(updated_seed && updated_combat, "wide GPU replay did not train both actor inputs");
    const auto added = std::span(gpu_candidate).subspan(layout.base_parameters);
    require(layout.complex_parameters == 0 || !std::ranges::equal(added, weights.subspan(layout.base_parameters)),
            "Wide GPU replay did not train the complex weights");

    std::array<std::vector<float>, 2> resident;
    for (unsigned step = 0; step < 3; ++step) {
        const unsigned role = step % 2;
        if (step) {
            resident[role].resize(weights.size());
            copy_shared_parameters(resident[1 - role], resident[role]);
        }
        require(train_cpu_network(spec.size, (*bank)[role], (*bank)[1 - role], *replay, gradient, candidate, .35f,
                                  &resident[role], workers.get()), "CPU shared Grokfast reference failed");
        require(gpu->submit_expanded_training((*bank)[role], (*bank)[1 - role], *replay, .35f, true, {}, role, true),
                "GPU-resident Grokfast submission failed");
        wait_result([&] { return gpu->read_expanded_training(gpu_candidate, {}); });
        require(close(gpu_candidate, candidate, 2e-6f), "GPU-resident Grokfast did not preserve shared and class averages");
        apply_shared_update((*bank)[role], gpu_candidate);
        publish_shared_weights(*bank, role);
        gpu->commit_expanded_update(++banks[0].revision);
        check_inference();
    }
    return 0;
}

template <WeightSet Family>
int gpu_full_complex() {
    constexpr auto &spec = combat_model(Family);
    constexpr auto layout = network_layout(spec.size);
    std::string error;
    auto gpu = make_combat_gpu(error, false, spec.size);
    if (!gpu) {
        std::cerr << error << '\n';
        return error == "Direct3D 11 hardware device unavailable" ? 77 : 1;
    }
    std::cout << gpu->device() << '\n';
    auto bank = std::make_unique<ModelWeights>(spec);
    initialize_model_weights(Family, *bank);
    if constexpr (layout.gated_residual) {
        constexpr auto &duel = combat_model(WeightSet::GrokfastFullComplexDuel);
        constexpr double ratio = static_cast<double>(spec.total_parameters()) / duel.total_parameters();
        static_assert(ratio > 1.49 && ratio < 1.5);
        static_assert(spec.grokfast && spec.shared && spec.gpu_required() && spec.gpu_supported());
        static_assert(spec.shared_parameters() == 2 * 1045920 && spec.private_parameters() == 2 * 2466743);
        static_assert(spec.version != duel.version);
        for (unsigned role = 0; role < classes; ++role)
            require(valid_weights((*bank)[role]), "Gated initializer exceeded the checkpoint weight bounds");
        std::stringstream checkpoint(std::ios::in | std::ios::out | std::ios::binary);
        CheckpointProgress progress{.trained = 5, .updates = {11, 0, 7}};
        write_checkpoint(checkpoint, spec, *bank, 123, progress);
        require(checkpoint.tellp() == std::streampos((4 + classes) * sizeof(std::uint64_t) +
                spec.total_parameters() * sizeof(float)), "Gated checkpoint did not store unique parameters once");
        const auto header = read_checkpoint_header(checkpoint);
        require(header && header->version == spec.version && header->compatibility == 123 &&
                header->progress.trained == 5 && header->progress.updates == progress.updates,
                "Gated checkpoint lost its identity or training counts");
        auto restored = std::make_unique<ModelWeights>(spec);
        require(!read_checkpoint_weights(checkpoint, duel, *restored, *header), "Duel accepted a gated checkpoint");
        require(read_checkpoint_weights(checkpoint, spec, *restored, *header), "Gated checkpoint could not reload");
        for (unsigned role = 0; role < classes; ++role)
            require(std::ranges::equal((*bank)[role], (*restored)[role]), "Gated checkpoint changed a class or shared weight");
        std::cout << "Gated checkpoint round trip: " << spec.total_parameters() / 2 << " complex coefficients, "
                  << ratio << " times Duel\n";
    }
    std::array banks{ModelBank{.revision = 1, .expanded = bank.get()}};
    const auto weights = (*bank)[0];
    auto replay = training_fixture();
    for (auto &sequence : *replay)
        for (auto &step : sequence) {
            if (!step.mask)
                continue;
            auto *neutral = step.observation.data() + NeutralContacts;
            neutral[Present] = neutral[Visible] = 1.f;
            neutral[Forward] = .4f;
            neutral[Right] = .3f;
            neutral[Facing] = .8f;
            neutral[FacingSide] = -.6f;
            neutral[VelocityForward] = .12f;
            neutral[VelocityRight] = .18f;
            step.sense = first_neutral_request;
            if constexpr (layout.complex_aim) {
                step.observation[SteeringYawError] = .024f;
                step.observation[SteeringPitchError] = -.017f;
                step.observation[SteeringYawMotion] = -.2f;
                step.observation[SteeringPitchMotion] = .3f;
                step.observation[SteeringTurnBudget] = .4f;
                if (step.aim_mask && step.action == 1) {
                    step.aim_objective = AimObjective::Complex;
                    step.aim_targets[0] = -.014f;
                    step.aim_targets[1] = .021f;
                }
            }
        }

    constexpr unsigned state_words = 2 * layout.memory_words();
    constexpr unsigned output_words = layout.output_words();
    std::array input{NetworkInput{(*replay)[0][burn_in].observation, {}, 0, 7},
                     NetworkInput{(*replay)[0][burn_in].observation, {}, 0, 7}};
    input[0].observation[LifeSeedImaginary] = -.7f;
    input[0].observation[OwnWaterReal] = .6f;
    input[0].observation[OwnWaterImaginary] = .8f;
    input[0].observation[SearchFriendlyCount] = .25f;
    input[0].observation[SearchHostileCount] = .5f;
    input[0].observation[SearchNeutralCount] = .75f;
    input[1].observation[LifeSeedImaginary] = layout.duel ? -.7f : .7f;
    input[0].observation[TargetYawError] = -1.f;
    input[1].observation[TargetYawError] = 1.f;
    for (auto &row : input) {
        row.observation[TargetYawCos] = std::cos(row.observation[TargetYawError] * std::numbers::pi_v<float>);
        row.observation[TargetYawSin] = std::sin(row.observation[TargetYawError] * std::numbers::pi_v<float>);
        row.observation[SteeringYawError] = row.observation[TargetYawError];
        row.observation[OwnWindupLeft] = .3f;
        row.observation[OwnRecoveryLeft] = .4f;
        if constexpr (layout.terrain_sensing) {
            row.observation[MapX] = .17f;
            row.observation[MapY] = -.18f;
            row.observation[CurvatureXY] = -.2f;
            row.observation[CurvatureXZ] = -.3f;
            row.observation[CurvatureYZ] = -.4f;
        }
    }
    constexpr unsigned floor_request = first_terrain_request + static_cast<unsigned>(TerrainTarget::Ahead);
    if constexpr (layout.terrain_sensing) {
        input[0].observation[CanProbeTerrain] = 1;
        input[0].observation[terrain_target_offset(static_cast<unsigned>(TerrainTarget::Ahead)) + PointPresent] = 1;
    }
    std::vector<float> state(input.size() * state_words), output(input.size() * output_words);
    std::vector<float> trace(layout.trace_values() * layout.components());
    const auto run = [&] {
        require(gpu->submit_expanded_inference(banks, input, state, 0), "Complex GPU inference submission failed");
        wait_result([&] { return gpu->read_expanded_inference(output, trace); });
        require(std::ranges::all_of(output, [](float v) { return std::isfinite(v); }) &&
                std::ranges::all_of(trace, [](float v) { return std::isfinite(v); }), "Complex GPU result was non-finite");
    };
    run();
    if constexpr (layout.terrain_sensing) {
        for (unsigned col : {static_cast<unsigned>(MapX), static_cast<unsigned>(MapY), static_cast<unsigned>(CurvatureXY),
                             static_cast<unsigned>(CurvatureXZ), static_cast<unsigned>(CurvatureYZ)})
            require(trace[2 * layout.terrain_column() + col - MapX] == input[0].observation[col],
                    "Terrain position or plane curvature did not reach its complex input component");
        constexpr unsigned skip = score_count + state_words;
        constexpr unsigned row = layout.terrain_sense_offset + (floor_request - first_terrain_request) * (layout.width + 1);
        require(output[skip + floor_request] == output[skip], "Zero terrain request weights changed the older policy prior");
        weights[2 * (row + layout.width)] = .25f;
        ++banks[0].revision;
        run();
        require(std::abs(output[skip + floor_request] - output[skip] - .25f) < 1e-6f &&
                output[output_words + skip + floor_request] == 0, "Terrain score or its availability mask did not reach GPU output");
        // Keep every terrain input equal for the steering seam comparison below.
        std::copy(input[0].observation.begin() + MapX, input[0].observation.end(), input[1].observation.begin() + MapX);
        weights[2 * (row + layout.width)] = 0.f;
        ++banks[0].revision;
        run();
    }
    require(trace[2 * layout.life_seed_column()] == input[0].observation[LifeSeed] &&
            trace[2 * layout.life_seed_column() + 1] == -.7f, "Complex life seed did not reach the encoder");
    require(trace[2 * layout.combat_column()] == input[0].observation[OwnCombat] &&
            trace[2 * layout.combat_column() + 1] == 0.f, "Combat duration did not reach the complex encoder");
    require(trace[2 * layout.water_column()] == .6f && trace[2 * layout.water_column() + 1] == .8f,
            "the complex water/breath feature did not reach GPU inference and replay encoding");
    for (unsigned group = 0; group < search_count_features; ++group)
        require(trace[2 * (layout.count_column() + group)] == input[0].observation[SearchFriendlyCount + group] &&
                    trace[2 * (layout.count_column() + group) + 1] == 0,
                "each census count reaches its own scalar-valued complex input with zero imaginary component");
    if constexpr (layout.duel) {
        const auto timing = 2 * (layout.life_seed_column() - timing_features);
        require(trace[timing] == .3f && trace[timing + 1] == .4f, "Duel timing did not reach the complex encoder");
        require(trace.back() != 0.f, "The final residual tile did not reach the GPU trace");
    }
    if constexpr (layout.complex_aim) {
        const auto pair = trace.data() + 2 * layout.complex_aim_column();
        const auto &observation = input[0].observation;
        require(std::abs(pair[0] - std::cos(observation[SteeringYawError] * std::numbers::pi_v<float>)) < 2e-6f &&
                std::abs(pair[1] - std::sin(observation[SteeringYawError] * std::numbers::pi_v<float>)) < 2e-6f &&
                pair[2] == observation[SteeringPitchError] && pair[3] == observation[SteeringPitchMotion] &&
                std::abs(pair[4] - std::cos(observation[SteeringYawMotion] * std::numbers::pi_v<float>)) < 2e-6f &&
                std::abs(pair[5] - std::sin(observation[SteeringYawMotion] * std::numbers::pi_v<float>)) < 2e-6f,
                "Circular yaw and bounded pitch did not reach the three complex GPU input columns");
        const unsigned pitch_bias = 2 * (layout.complex_aim_offset + FineSensitivity * (layout.width + 1) + layout.width) + 1;
        const unsigned pitch_output = layout.complex_aim_output() + 2 * FineSensitivity + 1;
        const auto old_pitch = output[pitch_output];
        weights[pitch_bias] += .25f;
        ++banks[0].revision;
        run();
        require(std::abs(output[pitch_output] - old_pitch - .25f) < 1e-6f,
                "Imaginary sensitivity did not reach the dedicated GPU output");
        weights[pitch_bias] -= .25f;
        ++banks[0].revision;
        run();
    }
    if constexpr (layout.gated_residual) {
        // Independently evaluate complete gated channels from the observed
        // encoder and recurrent outputs, including the partial final GPU tile.
        const auto complex_at = [](std::span<const float> data, unsigned p) {
            return std::complex<double>{data[2 * p], data[2 * p + 1]};
        };
        const auto branch = [&](unsigned offset, unsigned channel) {
            const auto row = offset + channel * layout.residual_columns;
            auto sum = complex_at(weights, row + layout.residual_columns - 1);
            for (unsigned k = 0; k < layout.memory_width; ++k)
                sum += complex_at(weights, row + k) * complex_at(std::span(output).subspan(score_count), k);
            for (unsigned k = 0; k < layout.width; ++k)
                sum += complex_at(weights, row + layout.memory_width + k) * complex_at(trace, layout.encoded_features + k);
            return sum;
        };
        constexpr auto trace_offset = layout.encoded_features + 2 * layout.width + 4 * layout.memory_width;
        for (const auto channel : {0u, layout.residual_private_width - 1, layout.residual_private_width, layout.residual_width - 1}) {
            const auto value = branch(layout.residual_offset, channel), gate = branch(layout.residual_gate_offset, channel);
            const auto activated = value / std::sqrt(1. + std::norm(value));
            const auto multiplier = std::complex<double>{1, gate.imag()} /
                ((1 + std::exp(-gate.real())) * std::sqrt(1 + gate.imag() * gate.imag()));
            require(std::abs(complex_at(trace, trace_offset + channel) - activated * multiplier) < 2e-6,
                    "Gated GPU channel disagreed with its complex reference");
        }
    }
    const auto recurrent = std::span(output).subspan(score_count, state_words);
    require(recurrent[1] != 0.f && recurrent[layout.memory_words() + 1] != 0.f,
            "Complex inference produced purely real recurrent state");
    for (unsigned axis = 0; axis < 2; ++axis) {
        const unsigned index = layout.complex_aim_output() + 2 * AimLock + axis;
        require(std::abs(output[index] - output[output_words + index]) < 1e-6f,
                "Complex steering broke continuity at the yaw wrap");
    }

    std::vector<float> candidate(weights.size()), average(weights.size());
    require(gpu->submit_expanded_training(weights, (*bank)[1], *replay, spec.learning_rate_scale(), true, {}),
            "Complex GPU replay submission failed");
    wait_result([&] { return gpu->read_expanded_training(candidate, average); });
    require(valid_weights(candidate), "Complex GPU replay returned invalid weights");
    for (unsigned group = 0; group < search_count_features; ++group) {
        bool trained = false;
        for (unsigned row = 0; row < layout.width; ++row) {
            const unsigned word = 2 * (row * (layout.encoded_features + 1) + layout.count_column() + group);
            trained |= average[word] != 0 || average[word + 1] != 0;
        }
        require(trained, "replay propagates a learned encoder gradient through each of the three census scalars");
    }
    const unsigned geometry = layout.contact_geometry_offset;
    const unsigned attention = geometry + complex_contact_parameters;
    std::vector<unsigned> layer_offsets{0u, layout.lstm_offset, layout.extra_lstm_offset, layout.decide_offset,
        layout.residual_offset, layout.residual_projection_offset, layout.output_offset, layout.contact_encoder_offset,
        layout.effect_encoder_offset, layout.sense_offset, layout.focus_offset, layout.aim_offset, geometry, attention};
    if constexpr (layout.gated_residual)
        layer_offsets.insert(layer_offsets.begin() + 5, layout.residual_gate_offset);
    for (unsigned head = 0; head < ComplexAimHeads; ++head) {
        const auto offset = layout.complex_aim_offset + head * (layout.width + 1);
        if (layer_offsets.back() != offset)
            layer_offsets.push_back(offset);
    }
    layer_offsets.push_back(layout.parameters);
    for (unsigned layer = 1; layer < layer_offsets.size(); ++layer) {
        bool real = false, imaginary = false;
        for (unsigned p = layer_offsets[layer - 1]; p < layer_offsets[layer]; ++p) {
            real |= average[2 * p] != 0.f;
            imaginary |= average[2 * p + 1] != 0.f;
        }
        // Replay exercises both score-based aim and all six complex steering heads.
        if (!real || !imaginary)
            throw std::runtime_error("Complex replay missed a gradient for the layer at " + std::to_string(layer_offsets[layer - 1]));
    }

    // Check the actual replay gradient through two recurrent decisions. Use a
    // zero-discount loss so each numerical probe only needs the online pass.
    auto two_steps = std::make_unique<Sequence>();
    for (unsigned i = 0; i < 2; ++i) {
        auto &step = (*two_steps)[burn_in + i];
        step = (*replay)[0][burn_in + i];
        step.discount = 0;
        step.action = 0;
        step.practice_action = score_count;
        step.focus_mask = 1u << 1;
        step.focus = 1;
        step.aim_mask = 1u << 1;
        step.aim_objective = AimObjective::Complex;
        step.aim_targets[0] = i == 0 ? -.014f : .0215f;
        step.aim_targets[1] = i == 0 ? .021f : -.015f;
        if constexpr (layout.terrain_sensing) {
            step.observation[MapX] = .17f;
            step.observation[CurvatureYZ] = -.4f;
            if (i == 1) {
                step.sense = floor_request;
                step.observation[CanProbeTerrain] = 1;
                step.observation[terrain_target_offset(static_cast<unsigned>(TerrainTarget::Ahead)) + PointPresent] = 1;
            }
        }
    }
    require(gpu->submit_expanded_training(weights, (*bank)[1], std::span(two_steps.get(), 1),
                                          spec.learning_rate_scale(), true, {}), "Complex gradient probe could not start");
    wait_result([&] { return gpu->read_expanded_training(candidate, average); });
    const auto loss = [&] {
        std::vector<float> memory(state_words), row(output_words);
        double total = 0;
        const auto huber = [](double error) {
            return std::abs(error) <= 1 ? .5 * error * error : std::abs(error) - .5;
        };
        for (unsigned i = 0; i < 2; ++i) {
            const auto &step = (*two_steps)[burn_in + i];
            const std::array sample{NetworkInput{step.observation, {}, 0, step.focus_mask}};
            require(gpu->submit_expanded_inference(banks, sample, memory), "Complex gradient probe inference failed");
            wait_result([&] { return gpu->read_expanded_inference(row); });
            std::copy_n(row.begin() + score_count, state_words, memory.begin());
            const float q = row[step.action] + row[score_count + state_words + step.sense] +
                            row[score_count + state_words + sense_actions + step.focus];
            total += huber(q - step.reward);
            {
                const AimVector goal = (std::numbers::pi / fine_aim_step) *
                    AimVector{step.aim_targets[0], step.aim_targets[1]};
                const double length = std::abs(goal);
                const double budget = step.observation[SteeringTurnBudget] / fine_aim_step;
                const std::array targets{AimVector{std::abs(goal.real()), std::abs(goal.imag())} / std::max(budget, length),
                    AimVector{std::abs(goal.real()), std::abs(goal.imag())} / std::max(1., length),
                    AimVector{std::clamp(goal.real(), 0., 1.), std::clamp(goal.imag(), 0., 1.)},
                    AimVector{std::clamp(-goal.real(), 0., 1.), std::clamp(-goal.imag(), 0., 1.)},
                    std::polar(1., std::numbers::pi * step.aim_targets[0]), AimVector{goal.imag(), 0}};
                for (unsigned head = 0; head < targets.size(); ++head) {
                    const auto word = layout.complex_aim_output() + 2 * head;
                    if (head == AimLock) {
                        const AimVector prediction{row[word], row[word + 1]};
                        const double magnitude = std::max(1e-6, std::abs(prediction));
                        total += (aim_alignment_weight / static_cast<double>(targets.size())) *
                            (.5 * std::norm(prediction / magnitude - targets[head]) + .005 * std::pow(magnitude - 1, 2));
                    } else
                        total += (aim_alignment_weight / static_cast<double>(targets.size())) *
                            (huber(row[word] - targets[head].real()) + huber(row[word + 1] - targets[head].imag()));
                }
            }
        }
        return total / 2;
    };
    std::vector probes{std::pair{0u, layout.lstm_offset}, std::pair{layout.lstm_offset, layout.decide_offset},
        std::pair{layout.residual_offset, layout.residual_projection_offset},
        std::pair{layout.residual_projection_offset, layout.output_offset}, std::pair{layout.sense_offset, layout.focus_offset},
        std::pair{geometry, attention}};
    if constexpr (layout.duel) {
        const unsigned gate_words = layout.extra_width * (layout.width + layout.extra_width + 1);
        const unsigned forget = layout.extra_lstm_offset + layout.extra_lstm_parameters + gate_words;
        probes.emplace_back(forget, forget + gate_words);
        probes.emplace_back(attention, attention + layout.attention_parameters);
    }
    if constexpr (layout.complex_aim)
        probes.emplace_back(layout.complex_aim_offset + AimLock * (layout.width + 1), layout.terrain_sense_offset);
    if constexpr (layout.terrain_sensing)
        probes.emplace_back(layout.terrain_sense_offset, layout.parameters);
    if constexpr (layout.gated_residual) {
        probes.emplace_back(layout.residual_gate_offset, layout.residual_projection_offset);
        probes.emplace_back(layout.residual_gate_offset + layout.residual_private_width * layout.residual_columns,
                            layout.residual_projection_offset);
    }
    for (const auto &[first, end] : probes) {
      for (unsigned component = layout.gated_residual ? 0 : 1; component < 2; ++component) {
        unsigned part = 2 * first + component;
        for (unsigned p = part + 2; p < 2 * end; p += 2)
            if (std::abs(average[p]) > std::abs(average[part]))
                part = p;
        const float original = weights[part];
        // The gated branch yields smaller slopes. A larger perturbation keeps
        // the difference visible in FP32 inference at the same error tolerance.
        constexpr float epsilon = layout.gated_residual ? .004f : .001f;
        weights[part] = original + epsilon;
        ++banks[0].revision;
        const double upper = loss();
        weights[part] = original - epsilon;
        ++banks[0].revision;
        const double lower = loss();
        weights[part] = original;
        const double slope = (upper - lower) / (2 * epsilon);
        if constexpr (layout.gated_residual)
            std::cout << "Gradient component " << part << ": GPU " << average[part] << ", numerical " << slope << '\n';
        if (std::abs(average[part] - slope) > (layout.gated_residual ? 6e-6 : 1e-4) + .025 * std::abs(slope))
            throw std::runtime_error("Complex replay finite difference disagreed at component " + std::to_string(part) +
                " (GPU " + std::to_string(average[part]) + ", numerical " + std::to_string(slope) + ")");
      }
    }
    std::vector<float> resident(weights.size());
    std::vector<std::uint32_t> shared((layout.parameters + 31) / 32);
    mark_shared_parameters(shared, spec.size);
    require(gpu->submit_expanded_training(weights, (*bank)[1], std::span(two_steps.get(), 1), spec.learning_rate_scale(),
                                          true, {}, 0, true), "Resident complex Grokfast replay could not start");
    wait_result([&] { return gpu->read_expanded_training(resident, {}); });
    for (unsigned i = 0; i < resident.size(); ++i) {
        const unsigned p = i / layout.components();
        const bool is_shared = (shared[p / 32] & (1u << (p % 32))) != 0;
        const float expected = is_shared ? weights[i] + (candidate[i] - weights[i]) / (classes - 1) : candidate[i];
        require(std::abs(resident[i] - expected) < 2e-6f, "GPU update changed the complex shared/class partition");
    }
    input[1].model = 1;
    ++banks[0].revision;
    run();
    std::ranges::copy(resident, weights.begin());
    publish_shared_weights(*bank, 0, spec.size);
    gpu->commit_expanded_update(++banks[0].revision);
    run();
    const auto cached = output;
    const auto replay_next_class = [&](std::uint64_t online_revision, std::span<float> result) {
        require(gpu->submit_expanded_training((*bank)[1], (*bank)[0], std::span(two_steps.get(), 1),
                                              spec.learning_rate_scale(), true, {}, 1, true, online_revision),
                "Complex replay for the next class could not start");
        wait_result([&] { return gpu->read_expanded_training(result, {}); });
    };
    replay_next_class(banks[0].revision, resident);
    replay_next_class(0, candidate);
    require(std::ranges::equal(resident, candidate), "GPU replay from resident and uploaded weights differed");
    ++banks[0].revision;
    run();
    require(std::ranges::equal(output, cached), "GPU cached complex banks differed from the accepted weights");
    for (auto &step : *two_steps)
        if (step.mask) {
            step.perception_active = 3;
            step.reward = 1.5f;
            step.search_action = default_search_controls;
            step.search_action[1] = .02f;
            step.release_mask = 1U << contacts_per_side;
            std::array<float, observed_contact_count> retention;
            retention.fill(4.f);
            step.perception_log_probability = perception_log_probability(default_search_controls, retention,
                step.search_action, step.release_mask, step.observation);
        }
    require(gpu->submit_expanded_training(weights, (*bank)[1], std::span(two_steps.get(), 1), spec.learning_rate_scale(),
                                         false, {}), "Complex perception replay could not start");
    wait_result([&] { return gpu->read_expanded_training(candidate, {}); });
    require(valid_weights(candidate) && !std::ranges::equal(std::span(candidate).subspan(2 * layout.search_offset),
                weights.subspan(2 * layout.search_offset)), "Complex replay failed to train query and retention heads");
    std::cout << "Complex GPU inference, circular aim, perception replay, recurrent gradients and resident Grokfast passed\n";
    return 0;
}
#endif
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--full-complex-checkpoints") {
            search_count_checkpoint_migration();
            full_complex_checkpoint_migration(load_profiles(fs::path(argv[2]) / "assets/core/combat_ai.lua"));
            std::cout << "PASS Full Complex steering defaults and v19/v20 checkpoint migration\n";
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--mounts") {
            const fs::path root = argv[2];
            const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
            mount_checkpoint_migration();
            water_checkpoint_migration();
            neural_mounts(root, profiles);
            mount_learning_rewards(root, profiles);
            std::cout << "PASS neural mounts and all-family checkpoint migration\n";
            return 0;
        }
#ifdef CURVED_TEST_COMBAT_GPU
        if (argc == 3 && std::string_view(argv[1]) == "--gpu-wide")
            return gpu_wide_parity(weight_set_from_name(argv[2]).value());
        if (argc == 2 && std::string_view(argv[1]) == "--gpu-full-complex")
            return gpu_full_complex<WeightSet::GrokfastFullComplex>();
        if (argc == 2 && std::string_view(argv[1]) == "--gpu-full-complex-duel")
            return gpu_full_complex<WeightSet::GrokfastFullComplexDuel>();
        if (argc == 2 && std::string_view(argv[1]) == "--gpu-full-complex-gated")
            return gpu_full_complex<WeightSet::GrokfastFullComplexGated>();
        if ((argc == 2 || argc == 3) && (std::string_view(argv[1]) == "--gpu" || std::string_view(argv[1]) == "--require-gpu"))
            return gpu_parity(std::string_view(argv[1]) == "--require-gpu", argc == 3 ? fs::path(argv[2]) : fs::current_path());
#endif
        require(argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--drill-only"), "Expected source and build directories [--drill-only]");
        const fs::path root = argv[1];
        const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
        const auto fixture = fs::path(argv[2]) / ("combat-learning-" + std::to_string(std::random_device{}()));
        if(argc == 4) {
            test_cell(root, profiles);
            std::cout << "PASS focused native combat drill geometry, moving targets and outcomes\n";
            return 0;
        }
        neutral_effect_requests(root, profiles);
        std::cout << "PASS neutral sensing limit, request identity and life seed\n";
        terrain_requests(root, profiles, WeightSet::GrokfastFullComplexDuel);
        terrain_requests(root, profiles, WeightSet::GrokfastFullComplexGated);
        std::cout << "PASS terrain context, stacked supports, point sight and route previews\n";
        spherical_combat_observations(root, profiles);
        network();
        contact_context_inputs();
        alignment_objective();
        fourier_aim_learning();
        complex_recurrence();
        focus_scoring();
        grokfast_training();
        parallel_replay_update();
        retained_observation();
        replay_lifecycle(profiles, fixture);
        projectile_miss_learning(root, profiles, WeightSet::Standard);
        projectile_miss_learning(root, profiles, WeightSet::Grokfast);
        ranged_lead(root, profiles);
        melee_miss_learning(root, profiles);
        death_learning(root, profiles);
        independent_aim_and_pressure(root, profiles);
        inference_deadline(profiles);
        mixed_teams(root, profiles);
        switch_models_in_combat(root, profiles);
        independent_team_models(root, profiles);
        mixed_faction_learning(profiles);
        test_cell(root, profiles);
        aim_rate_competition();
        accuracy_cell(root, profiles);
        class_abilities_cell(root, profiles);
        spawn_roster_filters(root);
        learned_target_focus(root, profiles);
        native_observation_values(root, profiles);
        projectile_threat_diplomacy(root, profiles);
        native_movement(root, profiles);
        tactical_freedom(root, profiles);
        mount_checkpoint_migration();
        water_checkpoint_migration();
        full_complex_checkpoint_migration(profiles);
        search_count_checkpoint_migration();
        neural_mounts(root, profiles);
        mount_learning_rewards(root, profiles);
        std::cout << "PASS neural mounting, route casts and observed mount states\n";
        std::cout << "PASS neural withdrawal choice and actions outside combat\n";
        combat_ownership(root, profiles);
        cover_and_extra_abilities(root, profiles);
        requested_combat_senses(root, profiles);
        sight_table_and_cadence(root, profiles);
        perception_and_aim(root, profiles);
        ground_effect_perception(root, profiles);
        std::cout << "PASS adaptive combat learning\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL adaptive combat learning: " << error.what() << '\n';
        return 1;
    }
}
