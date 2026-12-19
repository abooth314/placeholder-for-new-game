#include "app/ai_test_cell.hpp"
#include "ai/combat_learner.hpp"
#include "app/settings.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include "ui/ui.hpp"
#include "ui/combat_models.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include "ui/content_interface.hpp"
#include "ui/interface_models.hpp"
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace curved {
namespace fs = std::filesystem;
namespace {
using combat_ai::TrainingTrial;
constexpr std::array<std::string_view, 3> optimizer_names{"baseline", "higher-rate", "grokfast"};

std::string_view optimizer_name(TrainingTrial trial) {
    return optimizer_names.at(static_cast<unsigned>(trial));
}

} // namespace
fs::path ai_test_checkpoint(const fs::path &user, const CombatAiOptions &options, const CombatModelId &model) {
    if (!options.checkpoint.empty() && options.checkpoint_model == model)
        return fs::absolute(options.checkpoint);
    auto directory = combat_test_directory(user, model);
    if (options.ai_test_fresh)
        directory /= "fresh";
    if (options.training_trial)
        directory /= optimizer_name(*options.training_trial);
    if (options.ai_test_aim_objective)
        directory /= combat_ai::aim_objective_name(*options.ai_test_aim_objective);
    return directory / combat_ai::combat_model(model.weights).filename;
}

TrainingTrial ai_test_optimizer(std::string_view name) {
    const auto found = std::ranges::find(optimizer_names, name);
    if (found == optimizer_names.end())
        throw std::invalid_argument("--ai-test-optimizer expects baseline, higher-rate, or grokfast");
    return static_cast<TrainingTrial>(found - optimizer_names.begin());
}

std::vector<std::string> ai_test_classes(std::string_view csv) {
    std::vector<std::string> classes;
    while (true) {
        const auto comma = csv.find(',');
        auto name = csv.substr(0, comma);
        const auto begin = name.find_first_not_of(" \t");
        if (begin == name.npos)
            throw std::invalid_argument("Provide a comma-separated list of AI Test Cell classes.");
        name = name.substr(begin, name.find_last_not_of(" \t") - begin + 1);
        const auto id = name.find(':') != name.npos ? std::string(name) : "core:" + std::string(name);
        if (std::ranges::find(classes, id) != classes.end())
            throw std::invalid_argument("Duplicate AI Test Cell class " + id);
        classes.push_back(id);
        if (comma == csv.npos)
            return classes;
        csv.remove_prefix(comma + 1);
    }
}

DrillSetup ai_test_setup(std::string_view name) {
    if (name == "mixed") return DrillSetup::Mixed;
    if (name == "level") return DrillSetup::Level;
    if (name == "behind") return DrillSetup::Behind;
    if (name == "above") return DrillSetup::Above;
    if (name == "below") return DrillSetup::Below;
    throw std::invalid_argument("--ai-test-setup expects mixed, level, behind, above, or below");
}

DrillDistractions ai_test_distractions(std::string_view name) {
    if (name == "off") return DrillDistractions::Off;
    if (name == "contacts") return DrillDistractions::Contacts;
    if (name == "live-fire") return DrillDistractions::LiveFire;
    if (name == "abilities") return DrillDistractions::ClassAbilities;
    if (name == "mirror-duels") return DrillDistractions::MirrorDuels;
    throw std::invalid_argument("--ai-test-distractions expects off, contacts, live-fire, abilities, or mirror-duels");
}

CombatModelId configure_ai_test_cell(World &world, CombatSession &session, const fs::path &assets, const fs::path &user,
                                CombatAiOptions options, const CombatModelId &model) {
    Settings training;
    training.combat_ai_mode = options.mode.value_or(combat_ai::Mode::Learn);
    training.combat_ai_model = options.field_policy.empty()?model:field_model_id();
    const auto *drill = world.combat_drill();
    const bool mirror = drill && drill->active_distractions() == DrillDistractions::MirrorDuels;
    training.combat_ai_faction = mirror ? -1 : 0;
    if (training.combat_ai_mode == combat_ai::Mode::Off)
        throw std::invalid_argument("AI Test Cell requires Learn or Frozen combat AI.");
    if(!training.combat_ai_model.field) options.checkpoint = ai_test_checkpoint(user, options, model);
    options.checkpoint_model = model;
    session.configure(world, assets, user, training, options, 2);
    return training.combat_ai_model;
}

void start_ai_test_cell(World &world, CombatSession &session, const fs::path &assets, const fs::path &user,
                        CombatAiOptions options, CombatDrillOptions drill, const CombatModelId &model) {
    configure_ai_test_cell(world, session, assets, user, std::move(options), model);
    if (!session.error().empty())
        throw std::runtime_error(session.error());
    if (const auto *controller=world.combat_ai_controller(); controller && controller->field_policy()) {
        unsigned role{};
        for (const auto &unit:drill.classes)
            if (!controller->profile(unit,role))
                throw std::invalid_argument("No Field bank for AI Test Cell class " + unit);
    }
    world.start_combat_drill(std::move(drill));
    session.checkpoint(world);
}

int simulate_ai_test_cell(const fs::path &assets, const fs::path &user, const fs::path &output,
                         CombatAiOptions options, CombatDrillOptions drill, unsigned seconds) {
    auto catalog = load_catalog(assets, user, assets / "testingroom");
    author_combat_drill(catalog);
    auto recipe = combat_drill_recipe(catalog.factions.size(), drill);
    const auto seed = drill.seed;
    const auto radius = recipe.curvature_radius;
    const Terrain terrain(std::move(recipe), seed, radius);
    const auto props = combat_drill_props(terrain, drill);
    CombatSession session;
    World world(catalog, terrain, false, 64, std::span<const PropPlacement>{props}, false);
    const auto trial = options.training_trial;
    Settings profile;
    Input bindings;
    if (!trial && !options.ai_test_model)
        profile.load(user / "settings.json", bindings);
    auto selected = profile.combat_ai_model;
    if (options.ai_test_model || options.ai_test_fresh || options.ai_test_aim_objective)
        selected = {options.ai_test_model.value_or(selected.weights), {}};
    if (options.ai_test_model)
        options.checkpoint_model = selected;
    const auto checkpoint = !options.field_policy.empty()?options.field_policy:
        selected.field?field_model_folder(assets):ai_test_checkpoint(user, options, selected);
    const auto lessons=drill.lesson_levels;
    start_ai_test_cell(world, session, assets, user, std::move(options), std::move(drill), selected);
    const std::string initial_status(world.combat_ai_controller()->checkpoint_status());
    const auto initial_digest = world.combat_ai_controller()->digest();
    world.set_fast_forward(true);
    const auto started = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < seconds * 30; ++i) {
        world.step();
        session.checkpoint(world);
    }
    session.finish();
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const auto &learning = world.combat_ai_controller()->stats();
    auto report = ai_test_cell_report(world);
    if(!lessons.empty())report["lesson_levels"]=lessons;
    report.update({{"simulation_seconds", seconds}, {"wall_seconds", elapsed},
                   {"ticks_per_second", world.stats().ticks / elapsed},
                   {"updates_per_second", (learning.cpu_updates + learning.gpu_updates) / elapsed},
                   {"initial_checkpoint_status", initial_status}, {"initial_weights_digest", std::to_string(initial_digest)},
                   {"checkpoint_path", utf8_path(checkpoint)},
                   {"adaptive_combat_ai", session.report(world)}});
    if (trial) {
        const auto &model = combat_ai::combat_model(selected.weights);
        const float scale = model.learning_rate_scale() * (*trial == TrainingTrial::HigherRate ? 1.f + combat_ai::grokfast_gain : 1.f);
        report["training_trial"] = {{"optimizer", optimizer_name(*trial)}, {"rate_scale", scale}};
        if (*trial == TrainingTrial::Grokfast) {
            report["training_trial"]["ema_decay"] = combat_ai::grokfast_decay;
            report["training_trial"]["ema_gain"] = combat_ai::grokfast_gain;
        }
    }
    fs::create_directories(output);
    std::ofstream receipt(output / "ai-test-cell.json");
    receipt << report.dump(2) << '\n';
    if (!receipt)
        throw std::runtime_error("AI Test Cell receipt write failed.");
    if (!session.error().empty())
        throw std::runtime_error(session.error());
    return 0;
}

AiTestCellRequests draw_ai_test_cell(ContentInterface &interface,const World &world,const CombatModelLibrary &library,CombatModelId model,
                                      bool &use_checkpoint,bool show_fps,bool show_target,std::string_view log_status,bool external) {
    using Json=nlohmann::json;const auto &drill=*world.combat_drill();AiTestCellRequests result;
    const bool field=world.combat_ai_controller() && world.combat_ai_controller()->field_policy();
    const auto observe=[&] {
        Json lanes=Json::array(),setups=Json::array(),environments=Json::array();
        for(const auto setup:{DrillSetup::Mixed,DrillSetup::Level,DrillSetup::Behind,DrillSetup::Above,DrillSetup::Below})
            setups.push_back({{"id",static_cast<int>(setup)},{"label",drill_setup_name(setup)}});
        for(const auto environment:drill_distraction_levels)environments.push_back({{"id",static_cast<int>(environment)},{"label",drill_distractions_name(environment)}});
        for(const auto &lane:drill.lanes()) {
            const auto &score=lane.score();
            Json value={{"name",world.catalog().units.at(lane.base).name},{"skill_name",drill_skill_name(lane.skill)},
                {"setup_name",drill_setup_name(lane.setup)},{"bearing",lane.initial_bearing*180/std::numbers::pi},{"elevation",lane.elevation},
                {"ambush",lane.skill==DrillSkill::Ambush},{"tracking",lane.skill==DrillSkill::Tracking},{"ability",nullptr},
                {"score",{{"hits",score.hits},{"attempts",score.attempts},{"rounds",score.rounds},{"rounds_with_hit",score.rounds_with_hit},
                    {"sneaks",score.sneaks},{"openings",score.openings},{"vanishes",score.vanishes},{"moving_hits",score.moving_hits},
                    {"resolved_projectiles",score.resolved_projectiles},{"projectile_hits",score.projectile_hits},{"acquisitions",score.acquisitions},
                    {"acquisition_seconds",score.acquisition_ticks*limits::step},{"targets_seen",score.targets_seen},
                    {"first_side_wins",score.first_side_wins},{"second_side_wins",score.second_side_wins},{"duel_draws",score.duel_draws}}}};
            if(lane.ability.definition) {
                const auto &ability=lane.abilities[lane.ability.slot];value["ability"]={{"name",lane.ability.definition->name},
                    {"opportunities",ability.opportunities},{"casts",ability.casts},{"outcomes",ability.outcomes}};
            }
            lanes.push_back(std::move(value));
        }
        const auto first=log_status.substr(0,log_status.find('\n'));const auto last=log_status.rfind('\n');
        auto capabilities=Json::array({"test.setup","test.environment","test.focus"});
        if(!field)capabilities.push_back("test.checkpoint");
        if(!external)capabilities.push_back("test.model");
        return Json{{"capabilities",std::move(capabilities)},{"field",field},{"fixed_roster",external},
            {"training",world.combat_mode(0)==combat_ai::Mode::Learn},{"round",drill.round()},{"seed",drill.seed()},
            {"shaped",drill.shaped()},{"full_combat",drill.full_combat()},{"demonstrating",drill.demonstrating()},
            {"live_fire",drill.active_distractions()==DrillDistractions::LiveFire},{"mirror",drill.active_distractions()==DrillDistractions::MirrorDuels},
            {"abilities",drill.active_distractions()==DrillDistractions::ClassAbilities},{"requested_abilities",drill.distractions()==DrillDistractions::ClassAbilities},
            {"setup",static_cast<int>(drill.setup())},{"environment",static_cast<int>(drill.distractions())},
            {"setup_options",std::move(setups)},{"environment_options",std::move(environments)},{"lanes",std::move(lanes)},
            {"use_checkpoint",use_checkpoint},{"show_fps",show_fps},{"show_target",show_target},
            {"autonomous",world.combat_ai_controller() && world.combat_ai_controller()->autonomous()},
            {"log",{{"first",std::string(first)},{"full",std::string(log_status)},{"last",last==log_status.npos?std::string{}:std::string(log_status.substr(last+1))}}},
            {"model_library",observe_interface_models(library,model)}};
    };
    interface.widgets("test-cell","test-cell",observe,[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        const auto integer=[&](const char *field,int minimum,int maximum) {
            const auto &value=request.at(field);
            if(!value.is_number_integer() || value<minimum || value>maximum)throw std::runtime_error("Invalid Test Cell choice identity");
            return value.get<int>();
        };
        if((external && type=="test.model") || (field && type=="test.checkpoint"))
            throw std::runtime_error("That change is unavailable for this frozen roster");
        if(type=="test.model")result.model=interface_model(library,request.at("value").get<std::string>()).id;
        else if(type=="test.checkpoint")use_checkpoint=request.at("value").get<bool>();
        else if(type=="test.focus") {
            const auto index=integer("index",-1,static_cast<int>(drill.lanes().size())-1);
            if(index==-1)result.focus=Handle{};
            else if(index>=0 && index<static_cast<int>(drill.lanes().size()))result.focus=drill.lanes()[index].trainee;
            else throw std::runtime_error("Test Cell focus identity is unavailable");
        } else if(type=="test.setup") {
            const auto value=integer("value",0,static_cast<int>(DrillSetup::Mixed));
            if(value<0 || value>static_cast<int>(DrillSetup::Mixed))throw std::runtime_error("Unknown Test Cell target setup");
            result.setup=static_cast<DrillSetup>(value);
        } else if(type=="test.environment") {
            const auto value=integer("value",0,static_cast<int>(DrillDistractions::MirrorDuels));
            if(value<0 || value>static_cast<int>(DrillDistractions::MirrorDuels))throw std::runtime_error("Unknown Test Cell environment");
            result.distractions=static_cast<DrillDistractions>(value);
        } else throw std::runtime_error("Unknown Test Cell request");
        return Json{{"accepted",true}};
    });
    return result;
}
} // namespace curved
