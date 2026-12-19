#include "content/bot_profiles.hpp"
#include "app/combat_session.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/field_policy.hpp"
#include "app/combat_gpu.hpp"
#include "app/settings.hpp"
#include "app/training_log.hpp"
#include "app/training_metrics.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved {
using combat_ai::Mode;
using combat_ai::WeightSet;

std::optional<Mode> combat_ai_mode(std::string_view name) {
    return combat_ai::mode_from_name(name);
}

struct CombatSession::Model {
    CombatModelId id;
    std::filesystem::path checkpoint;
    std::unique_ptr<combat_ai::Learner> learner;
    std::string gpu_error;
    std::uint64_t saved_tick = 0;
    std::unique_ptr<TrainingLog> log;
};

CombatSession::CombatSession() = default;
CombatSession::~CombatSession() = default;

void CombatSession::configure(World &world, const std::filesystem::path &assets, const std::filesystem::path &user,
                              Settings &settings, const CombatAiOptions &options, std::size_t teams,
                              std::optional<std::array<int, 2>> learn_teams) {
    if (finished_ || (world_epoch_ && world_epoch_ != world.epoch())) {
        if (world_epoch_ == world.epoch())
            world.attach_combat_ai(nullptr);
        active_.clear();
        retired_.clear();
        configured_ = false;
        finished_ = false;
    }
    world_epoch_ = world.epoch();
    combat_ai::FactionModes modes{};
    const auto &factions = world.catalog().factions;
    const auto count = std::min({teams, factions.size(), max_factions});
    for (unsigned faction = 0; faction < count; ++faction)
        modes[faction] = settings.team_combat_mode(factions[faction], faction, count);
    if (learn_teams)
        for (const int team : *learn_teams)
            if (team >= 0 && static_cast<std::size_t>(team) < count)
                modes[team] = Mode::Learn;
    error_.clear();
    const auto restore_selection = [&] {
        if (!configured_)
            return;
        settings.combat_ai_model = applied_default_;
        settings.combat_ai_mode = applied_mode_;
        for (auto &[id, team] : settings.teams) {
            const auto found = applied_team_models_.find(id);
            team.model = found == applied_team_models_.end() ? std::optional<CombatModelId>{} : found->second;
            const auto mode = applied_team_modes_.find(id);
            team.mode = mode == applied_team_modes_.end() ? std::optional<Mode>{} : mode->second;
        }
    };
    if (!save_now()) {
        restore_selection();
        return;
    }
    World::FactionLearners assignments{};
    std::vector<std::unique_ptr<Model>> staged;
    try {
        const bool external=!options.field_policy.empty();
        if (external && ((!options.checkpoint.empty() || options.training_trial || options.ai_test_fresh ||
                       options.ai_test_single_action || options.ai_test_aim_objective || options.ai_test_model) ||
                       (options.mode && *options.mode!=Mode::Frozen)))
            throw std::invalid_argument("Field supports frozen inference only");
        for (unsigned faction = 0; faction < count; ++faction) {
            if (modes[faction] == Mode::Off)
                continue;
            const auto id = external?field_model_id():settings.team_combat_model(factions[faction]);
            const bool field=id.field;
            if(field) {
                if(id!=field_model_id() || options.training_trial || options.ai_test_fresh ||
                   options.ai_test_single_action || options.ai_test_aim_objective ||
                   (!options.checkpoint.empty() && options.checkpoint_model==id))
                    throw std::invalid_argument("Field is a read-only roster. Select a trainable model for checkpoint updates.");
                modes[faction]=Mode::Frozen;
            }
            const auto weights = id.weights;
            const auto checkpoint = field?std::filesystem::absolute(external?options.field_policy:field_model_folder(assets)):
                !options.checkpoint.empty() && options.checkpoint_model == id
                ? std::filesystem::absolute(options.checkpoint) : combat_checkpoint(user, id);
            const auto find_model = [&](auto &models) -> Model * {
                const auto found = std::ranges::find_if(models, [&](const auto &entry) {
                    return entry->id == id && entry->checkpoint == checkpoint && entry->learner->field_policy()==field;
                });
                return found == models.end() ? nullptr : found->get();
            };
            auto *selected = find_model(active_);
            if (!selected)
                selected = find_model(staged);
            if (selected) {
                if (modes[faction] == Mode::Learn)
                    selected->learner->prepare_training();
                if(!field && selected->learner->autonomous() && !selected->log) selected->log=std::make_unique<TrainingLog>(checkpoint,assets,id.copy);
                assignments[faction] = selected->learner.get();
                continue;
            }
            auto profiles = bot_learning_profiles(world.catalog());
            for (const auto &profile : profiles)
                if (!world.catalog().units.contains(profile.base))
                    throw std::runtime_error("Missing unit for combat profile " + profile.base);
            if(field) {
                auto entry=std::make_unique<Model>();
                entry->id=id;
                entry->checkpoint=checkpoint;
                const bool packaged=!external || checkpoint==std::filesystem::absolute(field_model_folder(assets));
                auto backend=std::make_unique<combat_ai::field::Frozen>(combat_ai::field::load_roster(checkpoint,packaged));
                entry->learner=std::make_unique<combat_ai::Learner>(std::move(profiles),std::filesystem::path{},
                    std::move(backend),combat_ai::field::frozen_options());
                assignments[faction]=entry->learner.get();
                staged.push_back(std::move(entry));
                continue;
            }
            const auto &model = combat_ai::combat_model(weights);
            bool training = false;
            for (std::size_t team = 0; team < count; ++team) {
                if (modes[team] == Mode::Learn && settings.team_combat_model(factions[team]) == id) {
                    training = true;
                    break;
                }
            }
            std::string gpu_error;
            auto compute = (options.cpu || (options.training_trial && model.compact()) || !model.gpu_supported())
                ? nullptr : make_combat_gpu(gpu_error, !options.cpu_los, model.size, training);
            if (model.gpu_required() && !compute)
                throw std::runtime_error(std::string(model.name) + " requires a DirectCompute GPU. " +
                    (options.cpu ? std::string("The CPU override is active.") : gpu_error));
            if (!id.copy.empty() && !std::filesystem::is_regular_file(filesystem_io_path(
                    combat_ai::existing_model_checkpoint(checkpoint, weights))))
                throw std::runtime_error("The selected bot model copy is missing its checkpoint.");
            const auto seed = options.ai_test_fresh ? std::filesystem::path{} : combat_model_seed(assets, weights);
            auto candidate = std::make_unique<combat_ai::Learner>(std::move(profiles), checkpoint, std::move(compute),
                combat_ai::LearnerOptions{.weights = weights, .trial = options.training_trial,
                    .independent_aim = !options.ai_test_single_action,
                    .aim_objective = options.ai_test_aim_objective, .seed_checkpoint = seed});
            if (!id.copy.empty() && candidate->checkpoint_status().starts_with("Checkpoint rejected"))
                throw std::runtime_error("The selected bot model copy has an invalid checkpoint.");
            if (weights == WeightSet::Grokfast && !candidate->save())
                throw std::runtime_error(std::string(candidate->checkpoint_status()));
            auto entry = std::make_unique<Model>();
            entry->id = id;
            entry->checkpoint = checkpoint;
            entry->learner = std::move(candidate);
            entry->gpu_error = std::move(gpu_error);
            entry->saved_tick = world.stats().ticks;
            if(model.autonomous()) entry->log=std::make_unique<TrainingLog>(checkpoint,assets,id.copy);
            assignments[faction] = entry->learner.get();
            staged.push_back(std::move(entry));
        }
    } catch (const std::exception &error) {
        error_ = std::string("Adaptive combat AI setup failed. ") + error.what();
        restore_selection();
        return;
    }
    world.attach_combat_ai(assignments, modes);
    for (auto it = active_.begin(); it != active_.end();) {
        if (std::ranges::find(assignments, (*it)->learner.get()) == assignments.end()) {
            if((*it)->log) {
                (*it)->log->poll(world,*(*it)->learner,true,true);
                (*it)->log->event("model_retired",training_learner_metrics(*(*it)->learner));
                (*it)->log->finish();(*it)->log.reset();
            }
            retired_.push_back(std::move(*it));
            it = active_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto &entry : staged) {
        for (auto it = retired_.begin(); it != retired_.end();) {
            if ((*it)->id == entry->id && (*it)->checkpoint == entry->checkpoint) {
                world.forget_combat_ai((*it)->learner.get());
                it = retired_.erase(it);
            } else {
                ++it;
            }
        }
        active_.push_back(std::move(entry));
    }
    applied_default_ = settings.combat_ai_model;
    applied_mode_ = settings.combat_ai_mode;
    applied_team_models_.clear();
    applied_team_modes_.clear();
    for (const auto &[id, team] : settings.teams) {
        applied_team_models_[id] = team.model;
        applied_team_modes_[id] = team.mode;
    }
    configured_ = true;
}

bool CombatSession::set_arena_opponent(World &world, int team, const CombatModelId &id, bool scripted) {
    if (!world.arena_match() || world.epoch() != world_epoch_ || finished_ ||
        team < 0 || static_cast<std::size_t>(team) >= world.faction_count())
        return false;
    const auto model = std::ranges::find_if(active_, [&](const auto &entry) { return entry->id == id; });
    if (model == active_.end())
        return false;
    World::FactionLearners assignments{};
    combat_ai::FactionModes modes{};
    for (unsigned faction = 0; faction < world.faction_count(); ++faction) {
        assignments[faction] = world.combat_ai_controller(static_cast<int>(faction));
        modes[faction] = world.combat_mode(static_cast<int>(faction));
    }
    // Keep both models in this session. The scripted side simply has no learner attached.
    assignments[team] = scripted ? nullptr : (*model)->learner.get();
    modes[team] = scripted ? Mode::Off : (*model)->learner->field_policy() ? Mode::Frozen : Mode::Learn;
    world.attach_combat_ai(assignments, modes);
    return true;
}

void CombatSession::checkpoint(const World &world,bool paused) {
    for (auto &entry : active_) {
        if(entry->log) entry->log->poll(world,*entry->learner,false,paused);
        if (entry->learner->mode() == Mode::Learn && world.stats().ticks - entry->saved_tick >= 900) {
            const bool saved=entry->learner->save();
            if(entry->log) entry->log->checkpoint_saved(*entry->learner,saved);
            if (!saved)
                error_ = "Adaptive combat AI checkpoint: " + std::string(entry->learner->checkpoint_status());
            entry->saved_tick = world.stats().ticks;
        }
    }
}

bool CombatSession::save_now() {
    bool saved = true;
    for (auto *group : {&active_, &retired_})
        for (auto &entry : *group) {
            if(entry->learner->field_policy())continue;
            const bool success=entry->learner->save();
            if(entry->log) entry->log->checkpoint_saved(*entry->learner,success);
            if (!success) {
                error_ = "Adaptive combat AI checkpoint: " + std::string(entry->learner->checkpoint_status());
                saved = false;
            }
        }
    return saved;
}

void CombatSession::finish() {
    for (auto *group : {&active_, &retired_})
        for (auto &entry : *group)
            entry->learner->end_world();
    save_now();
    for(auto *group:{&active_,&retired_}) for(auto &entry:*group) if(entry->log) {
        entry->log->event("final_learner",training_learner_metrics(*entry->learner));entry->log->finish();
    }
    finished_ = true;
}
std::string CombatSession::training_log_status() const {
    for(const auto &entry:active_) if(entry->log) return entry->log->status_text();
    return {};
}

nlohmann::json CombatSession::mount_report(const World &world) {
    const auto &mounts = world.stats().neural_mounts;
    return {{"cast_starts", mounts.starts}, {"cast_completions", mounts.completions},
            {"cast_cancellations", mounts.cancellations}, {"dismounts", mounts.dismounts},
            {"unnecessary_cancellations", mounts.unnecessary_cancellations},
            {"unnecessary_dismounts", mounts.unnecessary_dismounts},
            {"cancellation_cost", mounts.cancellation_cost}, {"dismount_cost", mounts.dismount_cost}};
}

nlohmann::json CombatSession::report(const World &world) const {
    const auto *controller = world.combat_ai_controller();
    if (!controller) {
        nlohmann::json result = {{"mode", "off"}, {"miss_penalty", world.combat_miss_penalty}};
        if (!error_.empty())
            result["error"] = error_;
        return result;
    }
    const auto &stats = controller->stats();
    const auto &model = combat_ai::combat_model(controller->weight_set());
    const auto primary = std::ranges::find_if(active_, [&](const auto &entry) {
        return entry->learner.get() == controller;
    });
    const auto components = combat_ai::network_layout(model.size).components();
    nlohmann::json result = {{"mode", combat_ai::mode_name(controller->mode())},
                             {"weight_set", combat_ai::weight_set_name(controller->weight_set())},
                             {"model_copy", primary == active_.end() ? std::string{} : (*primary)->id.copy},
                             {"parameters_per_class", model.parameters_per_class() / components},
                             {"shared_parameters", model.shared_parameters() / components},
                             {"unique_parameters", model.total_parameters() / components},
                             {"components_per_weight", components},
                             {"miss_penalty", world.combat_miss_penalty},
                             {"backend", controller->device()},
                             {"gpu_error", primary == active_.end() ? std::string{} : (*primary)->gpu_error},
                             {"weights_digest", std::to_string(controller->digest())},
                             {"checkpoint", controller->checkpoint_status()}, {"gpu_inferences", stats.gpu_inferences},
                             {"cpu_inferences", stats.cpu_inferences}, {"missed", stats.missed},
                             {"gpu_updates", stats.gpu_updates}, {"cpu_updates", stats.cpu_updates},
                             {"rejected_updates", stats.rejected_updates}, {"deaths", stats.deaths},
                             {"episodes", stats.episodes}, {"delayed_rewards", stats.delayed_rewards},
                             {"jumps", stats.jumps}, {"sprint_ticks", stats.sprint_ticks},
                             {"aim_changes", stats.aim_changes}, {"aimed_attacks", stats.aimed_attacks},
                             {"independent_aim", controller->independent_aim()},
                             {"aim_objective", combat_ai::aim_objective_name(controller->aim_objective())},
                             {"projectile_aim_objective", combat_ai::aim_objective_name(controller->aim_objective(true))},
                             {"alignment_decisions", stats.alignment_decisions},
                             {"fourier_aim_decisions", stats.fourier_aim_decisions},
                             {"complex_aim", {{"hold", stats.complex_aim_holds}, {"coarse", stats.complex_aim_coarse},
                                              {"fine", stats.complex_aim_fine}}},
                             {"turn_and_attack", stats.turn_and_attack},
                             {"missed_melee_openings", stats.missed_melee_openings},
                             {"passive_melee_waits", stats.passive_melee_waits},
                             {"giving_ground_ticks", stats.giving_ground_ticks},
                             {"rotations", stats.rotations}, {"objective_rewards", stats.objective_rewards}};
    const auto &objectives = world.autonomous_objective_stats();
    if(controller->field_policy()) {
        constexpr auto n=sizeof(combat_ai::field::Weights)/sizeof(float);
        result["weight_set"]="Field";
        result["field_format"]=combat_ai::field::version;
        result["field_roles"]=combat_ai::field::roles;
        result["field_sweep_counts"]=stats.field_sweeps;
        result["field_sweep_base_radii"]=combat_ai::field::radii;
        result["field_search"]={{"steered",stats.field_steered},{"release_requests",stats.field_release_requests},
            {"radius_total_m",stats.field_radius_total},{"outer_arc_total_rad",stats.field_arc_total}};
        result["learning_method"]="offline_field_inference_only";
        result["field_plans"]={{"names",combat_ai::field::plans},{"counts",stats.field_plans}};
        result["field_skills"]={{"names",combat_ai::field::skills},{"counts",stats.field_skills}};
        if(const auto *frozen=dynamic_cast<const combat_ai::field::Frozen *>(controller->compute())) {
            for(auto role:combat_ai::field::roles) {
                const auto &bank=*frozen->roster()[role];
                result["field_banks"].push_back({{"role",role},{"initialization_seed",bank.seed},
                    {"digest",std::to_string(bank.digest)}});
            }
        }
        result["aim_objective"]=result["projectile_aim_objective"]="direct_look";
        result["parameter_format"]="FP32 dense and recurrent gates with complex recurrent state";
        result["parameters_per_class"]=result["fp32_parameters_per_class"]=n;
        result["unique_parameters"]=result["unique_fp32_parameters"]=n*std::size(combat_ai::field::roles);
        result["shared_parameters"]=0;
        result["components_per_weight"]=1;
        result["parameter_units"]="stored_fp32_words";
        result["lstm_complex_widths"]={8,8,8};
        result["input_schema_version"]=combat_ai::typed_schema_version;
        result["clock_period_bounds"]={2,32};
        result["clock_closed_leak"]=.1;
    } else if(model.autonomous()) {
        result["learning_method"]="recurrent_actor_critic_vtrace";
        result["aim_objective"]=result["projectile_aim_objective"]="direct_look";
        if(model.typed_clocked()) {
            result["parameter_format"]="FP32 real gates and packed complex coefficients";
            result["parameters_per_class"]=model.parameters_per_class();result["shared_parameters"]=0;
            result["unique_parameters"]=model.total_parameters();result["components_per_weight"]=1;
            result["parameter_units"]="stored_fp32_words";
            result["fp32_parameters_per_class"]=model.parameters_per_class();
            result["unique_fp32_parameters"]=model.total_parameters();
            result["dense_widths"]={768,512,512,384};result["lstm_complex_widths"]={384,384,384};
            result["typed_input_columns"]=combat_ai::typed_input_columns;
            result["input_schema_version"]=combat_ai::typed_schema_version;
            result["clock_period_bounds"]={combat_ai::typed_clock_min,combat_ai::typed_clock_max};
            result["clock_closed_leak"]=combat_ai::typed_clock_leak;
        } else result["core_complex_coefficients"]=combat_ai::AutonomousLayout::core_coefficients;
        result["replay"]={{"burn_in",combat_ai::autonomous_burn_in},{"learn_steps",combat_ai::autonomous_learn_steps},
            {"discount",.997},{"trace_lambda",.95},{"learning_rate",.0005},
            {"goal_period_decisions",combat_ai::autonomous_goal_period},
            {"control_standard_deviation",.35},{"trigger_score","magnitude_squared"},
            {"trigger_threshold",combat_ai::autonomous_trigger_threshold_squared},
            {"trigger_slope",combat_ai::autonomous_trigger_slope}};
        if(model.typed_clocked()) {
            result["replay"]["trigger_score"]="real_logit";
            result["replay"]["trigger_threshold"]=0;result["replay"]["trigger_slope"]=1;
            result["replay"]["canonical_request_count"]=combat_ai::typed_requests;
            result["replay"]["training_protocol_version"]=2;
            result["replay"]["optimizer"]="centered core Adam after Grokfast";
            result["replay"]["adam"]={{"beta1",.9},{"beta2",.999},{"epsilon",1.e-8}};
            result["replay"]["centered_core"]={{"feature_mean_decay",.95},{"bias_compensation",true},{"warmup_updates",16}};
            result["replay"]["optimizer_resume"]="per-class moments, feature means, Grokfast averages and replay restart on checkpoint reload";
            result["replay"]["request_label_weights"]={{"positive",1},{"negative",.125}};
        }
        result["objective_archive"]={{"records",stats.objective_archive_records},
            {"capacity_per_class",combat_ai::autonomous_retained_records_per_class},
            {"pinned_fallback_evictions",stats.objective_archive_evictions}};
    }
    if (std::ranges::any_of(world.combat_ai_controllers(), [](const auto *learner) { return learner->autonomous(); })) {
        result["autonomous_objectives"] = {{"goal_changes", objectives.goal_changes},
            {"use_requests", objectives.use_requests}, {"uses_accepted", objectives.uses_accepted}};
    }
    for (unsigned faction = 0; faction < world.faction_count(); ++faction) {
        result["teams"][world.catalog().factions[faction].id] = combat_ai::mode_name(world.combat_mode(faction));
        const auto *team_learner = world.combat_ai_controller(static_cast<int>(faction));
        if (!team_learner)
            continue;
        for (const auto &entry : active_)
            if (entry->learner.get() == team_learner) {
                const auto &team_stats = team_learner->stats();
                result["team_models"][world.catalog().factions[faction].id] = {
                    {"weight_set", team_learner->field_policy()?"Field":combat_ai::weight_set_name(entry->id.weights)}, {"model_copy", entry->id.copy},
                    {"mode", combat_ai::mode_name(world.combat_mode(faction))}, {"backend", team_learner->device()},
                    {"checkpoint", team_learner->checkpoint_status()}, {"gpu_error", entry->gpu_error},
                    {"weights_digest", std::to_string(team_learner->digest())},
                    {"gpu_inferences", team_stats.gpu_inferences}, {"cpu_inferences", team_stats.cpu_inferences},
                    {"missed", team_stats.missed},
                    {"gpu_updates", team_stats.gpu_updates}, {"cpu_updates", team_stats.cpu_updates}};
                break;
            }
    }
    result["sense_requests"] = {{"effects", stats.sense_requests[static_cast<unsigned>(combat_ai::SenseKind::Effects)]},
                                {"cover", stats.sense_requests[static_cast<unsigned>(combat_ai::SenseKind::Cover)]},
                                {"floor", stats.sense_requests[static_cast<unsigned>(combat_ai::SenseKind::Floor)]},
                                {"route", stats.sense_requests[static_cast<unsigned>(combat_ai::SenseKind::Route)]},
                                {"view", stats.sense_requests[static_cast<unsigned>(combat_ai::SenseKind::View)]}};
    result["target_focus"] = {{"kept", stats.focus_keeps}, {"selected", stats.focus_selections}};
    const auto &events = world.stats();
    result["projectile_outcomes"] = {{"arrows_missed", events.projectile_arrows_missed},
                                     {"arrows_shielded", events.projectile_arrows_shielded},
                                     {"magic_missed", events.projectile_magic_missed},
                                     {"magic_expired", events.projectile_magic_expired}};
    for (const auto &[id, unit] : world.catalog().units) {
        unsigned model = 0;
        if (controller->profile(id, model))
            result["classes"][id] = {{"decisions", stats.decisions[model]}, {"updates", stats.updates[model]}};
    }
    for (unsigned i = 0; i < combat_ai::intent_names.size(); ++i)
        result["intents"][combat_ai::intent_names[i]] = stats.intents[i];
    const auto &sight = world.combat_sight_stats();
    result["cover"] = {{"table_rays", sight.cover_table_rays}, {"cpu_rays", sight.cover_cpu_rays},
                       {"deferred_rays", sight.cover_deferred}, {"reused_positions", sight.cover_reused}};
    const auto *compute = controller->compute();
    result["sight"] = {{"available", compute && compute->sight_available() && world.terrain().sight_bounds().side != 0},
                       {"error", compute ? compute->sight_error() : std::string_view{}},
                       {"batches", sight.batches}, {"rays", sight.rays}, {"ready", sight.ready}, {"late", sight.late},
                       {"clear", sight.clear}, {"blocked", sight.blocked}, {"terrain_clear", sight.terrain_clear},
                       {"uncertain", sight.uncertain}, {"used_clear", sight.used_clear}, {"used_blocked", sight.used_blocked},
                       {"used_terrain_clear", sight.used_terrain_clear}, {"refreshes", sight.refreshes},
                       {"cpu_rays", sight.cpu_rays}, {"reused_geometry", sight.reused_geometry},
                       {"deferred", sight.deferred}, {"peak_refreshes_per_tick", sight.peak_refreshes_per_tick},
                       {"table_clear", sight.table_clear}, {"table_blocked", sight.table_blocked},
                       {"table_terrain_only", sight.table_terrain_only}, {"table_structures_only", sight.table_structures_only},
                       {"table_rows", sight.table_rows}};
    if (!error_.empty())
        result["error"] = error_;
    for(const auto &entry:active_) if(entry->log)
        result["training_logs"][std::string(combat_ai::weight_set_name(entry->id.weights))+":"+entry->id.copy]=entry->log->status();
    return result;
}
} // namespace curved
