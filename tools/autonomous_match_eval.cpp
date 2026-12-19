#include "app/combat_gpu.hpp"
#include "sim/world.hpp"
#include "app/training_objective_curriculum.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace curved;
using namespace curved::combat_ai;
namespace fs = std::filesystem;
namespace eval = curved::autonomous_eval;

namespace {
void check_placement(const Catalog &catalog, std::uint32_t seed, const SpawnRosters &rosters, SpawnPauses pauses) {
    const Terrain terrain(catalog.maps.front(), seed);
    for (unsigned stage = 0; stage <= eval::normal_stage; ++stage) {
        auto rules = ArenaRules::domination();
        rules.fighters_per_team = 3; rules.round_seconds = 10; rules.round_limit = 2; rules.randomize_team_spawns = true;
        World world(catalog, terrain, false, 6, std::nullopt, false, rosters, std::nullopt, rules, pauses, seed);
        world.ai = world.combat = false;
        eval::ObjectiveCurriculum placement(stage, seed);
        placement.place_new_bodies(world);
        const auto initial = placement.placements();
        if (stage < eval::normal_stage && (initial != 6 || placement.post(0) == placement.post(1)))
            throw std::runtime_error("Curriculum did not place both complete teams at distinct posts");
        if (stage == eval::normal_stage && initial != 0) throw std::runtime_error("Normal stage changed deployments");
        const auto victim = world.actors().front();
        if (!world.kill(victim)) throw std::runtime_error("Could not exercise native curriculum respawn");
        for (unsigned tick = 0; tick < 330; ++tick) {
            world.step(); placement.place_new_bodies(world);
            for (const auto handle : world.actors()) {
                const auto *actor = world.inspect(handle);
                const double radius = catalog.units.at(actor->base).radius;
                if (!world.supported(actor->position, radius) || !world.position_clear(actor->position, radius, handle))
                    throw std::runtime_error("Curriculum body lacks legal native footing/clearance");
            }
        }
        if (world.arena_match()->round() != 2 || (stage < eval::normal_stage && placement.placements() != 13))
            throw std::runtime_error("Curriculum opening/respawn/round-reset placement count changed");
        std::cout << "placement_check seed=" << seed << " stage=" << stage << " radius=" << placement.radius()
                  << " placements=" << placement.placements() << " round=" << world.arena_match()->round()
                  << " minimum_m=" << placement.minimum_radius() << " maximum_m=" << placement.maximum_radius() << std::endl;
    }
    std::cout << "placement_check=passed GPU=unused checkpoint=untouched policy=not_run" << std::endl;
}
}

int main(int argc, char **argv) {
    try {
        if (argc < 6)
            throw std::runtime_error("Usage: curved_autonomous_match_eval ROOT CHECKPOINT|fresh FIRST_SEED SEED_PAIRS ROUND_SECONDS [--learn] [--objective-curriculum] [--curriculum-pairs-per-stage N] [--check-curriculum-placement]");
        bool practice = false, curriculum = false, placement_check = false, stage_option = false;
        unsigned pairs_per_stage = 2;
        auto family=WeightSet::AutonomousComplex;
        for (int argument = 6; argument < argc; ++argument) {
            const std::string_view option = argv[argument];
            if (option == "--model" && argument+1<argc) {
                const auto selected=weight_set_from_name(argv[++argument]);
                if(!selected || !autonomous_family(*selected)) throw std::runtime_error("Expected an autonomous --model family");
                family=*selected;
            }
            else if (option == "--learn") practice = true;
            else if (option == "--objective-curriculum") curriculum = true;
            else if (option == "--check-curriculum-placement") placement_check = true;
            else if (option == "--curriculum-pairs-per-stage" && argument + 1 < argc) {
                const int value = std::stoi(argv[++argument]);
                if (value < 1 || value > 1000) throw std::runtime_error("Expected 1–1000 curriculum seed pairs per stage");
                pairs_per_stage = static_cast<unsigned>(value); stage_option = true;
            } else throw std::runtime_error("Unknown or incomplete evaluator option: " + std::string(option));
        }
        if ((stage_option || placement_check) && !curriculum)
            throw std::runtime_error("Curriculum options require --objective-curriculum");
        const fs::path root = fs::absolute(argv[1]);
        const bool fresh = std::string_view(argv[2]) == "fresh";
        const auto checkpoint = fresh ? fs::path{} : fs::absolute(argv[2]);
        if (practice && fresh && !placement_check) throw std::runtime_error("Learn requires a checkpoint path for saving progress");
        const bool load = !fresh && fs::is_regular_file(checkpoint);
        if (!fresh && !practice && !load && !placement_check) throw std::runtime_error("Checkpoint file missing");
        const auto first_seed = static_cast<std::uint32_t>(std::stoul(argv[3]));
        const int pairs = std::stoi(argv[4]), seconds = std::stoi(argv[5]);
        if (pairs < 1 || pairs > 1000 || seconds < 10 || seconds > ArenaRules::max_round_seconds)
            throw std::runtime_error("Expected 1–1000 seed pairs and 10–3600 seconds");
        const auto assets = root / "assets";
        const auto catalog = load_catalog(assets, {}, assets / "arena", {}, "arena:waypost");
        auto rules = ArenaRules::domination();
        rules.fighters_per_team = 3;
        rules.round_limit = 1;
        rules.round_seconds = seconds;
        rules.randomize_team_spawns = true;
        SpawnPauses pauses{};
        for (unsigned team = 2; team < catalog.factions.size(); ++team) pauses[team] = true;
        SpawnRosters rosters{};
        for (auto &roster : rosters) roster = std::vector<std::string>{"core:archer", "core:swordsman", "core:arcanist"};
        if (placement_check) { check_placement(catalog, first_seed, rosters, pauses); return 0; }
        std::string error;
        auto gpu = make_combat_gpu(error, false, combat_model(family).size, practice);
        if (!gpu) throw std::runtime_error(error);
        Learner learner(load_profiles(assets / "core/combat_ai.lua"), checkpoint, std::move(gpu),
                        {.weights = family});
        if (load && learner.checkpoint_status() != "Checkpoint loaded")
            throw std::runtime_error(std::string(learner.checkpoint_status()));
        const auto initial_digest = learner.digest();
        std::cout << "mode=" << (practice ? "Learn" : "Frozen") << " model=" << learner.checkpoint_status()
                  << " weights_digest=" << initial_digest << " gpu=" << learner.device()
                  << " seed_pairs=" << pairs << " teams=3v3 seconds=" << seconds
                  << " objective_curriculum=" << (curriculum ? "on" : "off") << " pairs_per_stage=" << pairs_per_stage << std::endl;
        std::cout << "seed,neural_side,outcome,neural_score,scripted_score,neural_kills,scripted_kills,decisions,missed,goal_changes,reason,neural_captures,scripted_captures,neural_best_capture,scripted_best_capture,curriculum_stage,curriculum_radius,post0,post1,curriculum_placements,placement_min_m,placement_max_m\n";
        int wins = 0, losses = 0, draws = 0;
        for (int index = 0; index < pairs; ++index) {
            const auto seed = first_seed + static_cast<unsigned>(index);
            const Terrain terrain(catalog.maps.front(), seed);
            for (int side = 0; side < 2; ++side) {
                auto world = std::make_unique<World>(catalog, terrain, false, 6, std::nullopt, false,
                    rosters, std::nullopt, rules, pauses, seed);
                FactionModes modes{};
                modes[side] = practice ? Mode::Learn : Mode::Frozen;
                world->attach_combat_ai(&learner, modes);
                world->set_fast_forward(true);
                const unsigned stage = curriculum ? std::min(static_cast<unsigned>(index) / pairs_per_stage, eval::normal_stage) : eval::normal_stage;
                eval::ObjectiveCurriculum placement(stage, seed);
                placement.place_new_bodies(*world, &learner);
                eval::ObjectiveEvents events;
                const auto before = learner.stats().gpu_inferences;
                const auto missed = learner.stats().missed;
                const auto *match = world->arena_match();
                const unsigned limit = static_cast<unsigned>(seconds + 1) * 30;
                for (unsigned tick = 0; match && match->ready() && !match->complete() && tick < limit; ++tick) {
                    world->step();
                    events.observe(*match);
                    if (!match->complete()) placement.place_new_bodies(*world, &learner);
                }
                if (!match || !match->complete()) throw std::runtime_error("Arena failed to reach a match result");
                const auto count = learner.stats().gpu_inferences - before;
                if (!count) throw std::runtime_error("No autonomous policy decisions reached the match");
                const auto &result = match->last_result();
                const auto &ours = result.teams[side], &theirs = result.teams[1-side];
                const char *outcome;
                if (result.winner == side) { outcome = "win"; ++wins; }
                else if (result.winner < 0) { outcome = "draw"; ++draws; }
                else { outcome = "loss"; ++losses; }
                std::cout << seed << ',' << side << ',' << outcome << ',' << ours.score << ',' << theirs.score << ','
                          << ours.kills << ',' << theirs.kills << ',' << count << ',' << learner.stats().missed - missed << ','
                          << world->autonomous_objective_stats().goal_changes << ',' << match->last_end_name() << ','
                          << events.captures[side] << ',' << events.captures[1-side] << ','
                          << events.best_progress[side] << ',' << events.best_progress[1-side] << ','
                          << (stage == eval::normal_stage ? "normal" : std::to_string(stage)) << ',' << placement.radius() << ','
                          << placement.post(0) << ',' << placement.post(1) << ',' << placement.placements() << ','
                          << placement.minimum_radius() << ',' << placement.maximum_radius() << std::endl;
                if (practice && !learner.save()) throw std::runtime_error(std::string(learner.checkpoint_status()));
                world->attach_combat_ai(nullptr);
                learner.end_world();
            }
        }
        const auto final_digest = learner.digest();
        if (!practice && final_digest != initial_digest) throw std::runtime_error("Frozen weights changed during evaluation");
        std::cout << "wins=" << wins << " losses=" << losses << " draws=" << draws
                  << " training_updates=" << learner.training_updates() << " final_digest=" << final_digest << std::endl;
        return 0;
    } catch (const std::exception &failure) {
        std::cerr << failure.what() << std::endl;
        return 1;
    }
}
