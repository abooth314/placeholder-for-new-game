#include "app/training_metrics.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include "sim/combat_drill.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <nlohmann/json.hpp>

namespace curved {
namespace {
using Json=nlohmann::json;
Json moments(const combat_ai::ScalarMoments &value) {
    Json result{{"count",value.count},{"nonfinite",value.nonfinite}};
    if(value.count) {
        const double mean=value.sum/value.count;
        result.update({{"mean",mean},{"stddev",std::sqrt(std::max(0.,value.sum_squared/value.count-mean*mean))},
                       {"min",value.minimum},{"max",value.maximum}});
    }
    return result;
}
Json drill_controls(const CombatDrill::Results &before,const CombatDrill::Results &after) {
    const auto count=after.autonomous_commands-before.autonomous_commands;
    Json result{{"commands",count},{"pitch_limit_decisions",after.pitch_limit_decisions-before.pitch_limit_decisions},
        {"native_receipts",after.native_receipts-before.native_receipts},
        {"accepted_weapon_receipts",after.accepted_weapon_receipts-before.accepted_weapon_receipts}};
    if(!count) return result;
    constexpr std::array names{"look_yaw_rad_s","look_pitch_rad_s","move_forward","move_right"};
    for(unsigned i=0;i<names.size();++i) {
        const double mean=(after.control_sum[i]-before.control_sum[i])/count;
        result[names[i]]={{"mean",mean},{"stddev",std::sqrt(std::max(0.,(after.control_squared[i]-before.control_squared[i])/count-mean*mean))}};
    }
    result["mean_body_pitch_rad"]=(after.pitch_sum-before.pitch_sum)/count;
    result["pitch_limit_fraction"]=double(after.pitch_limit_decisions-before.pitch_limit_decisions)/count;
    return result;
}
nlohmann::json result_data(const CombatDrill::Results &result) {
    Json data={{"rounds", result.rounds}, {"attempts", result.attempts}, {"hits", result.hits},
            {"primary_choices", result.primary_choices}, {"release_choices", result.release_choices},
            {"secondary_choices", result.secondary_choices}, {"rounds_with_hit", result.rounds_with_hit},
            {"first_hit_ticks", result.first_hit_ticks},
            {"heals",result.heals},{"rounds_with_heal",result.rounds_with_heal},{"first_heal_ticks",result.first_heal_ticks},
            {"effective_healing",result.effective_healing},
            {"mean_first_hit_seconds", result.rounds_with_hit
                ? nlohmann::json(result.first_hit_ticks * limits::step / result.rounds_with_hit)
                : nlohmann::json(nullptr)},
            {"decisions", result.decisions}, {"aligned_decisions", result.aligned},
            {"moving_target_decisions", result.moving_decisions}, {"moving_target_hits", result.moving_hits},
            {"rounds_with_moving_hit", result.rounds_with_moving_hit},
            {"targets_seen", result.targets_seen}, {"acquisitions", result.acquisitions},
            {"mean_acquisition_seconds", result.acquisitions ? nlohmann::json(result.acquisition_ticks * limits::step / result.acquisitions)
                                                               : nlohmann::json(nullptr)},
            {"aligned_first_hits", result.aligned_first_hits},
            {"mean_alignment_to_hit_seconds", result.aligned_first_hits
                ? nlohmann::json(result.alignment_to_hit_ticks * limits::step / result.aligned_first_hits) : nlohmann::json(nullptr)},
            {"resolved_projectiles", result.resolved_projectiles}, {"projectile_hits", result.projectile_hits},
            {"projectile_accuracy", result.resolved_projectiles
                ? nlohmann::json(static_cast<double>(result.projectile_hits) / result.resolved_projectiles) : nlohmann::json(nullptr)},
            {"turns_rewarded", result.turns_rewarded},
            {"judgments", result.judgments}, {"sneak_entries", result.sneaks},
            {"sneak_openings", result.openings}, {"vanishes", result.vanishes},
            {"friendly_contact_decisions", result.friendly_contact_decisions},
            {"multiple_hostile_decisions", result.multiple_hostile_decisions},
            {"projectile_threat_decisions", result.projectile_threat_decisions},
            {"first_side_wins", result.first_side_wins}, {"second_side_wins", result.second_side_wins},
            {"duel_draws", result.duel_draws}};
    data["autonomous_controls"]=drill_controls({},result);
    return data;
}
Json result_delta(const CombatDrill::Results &before,const CombatDrill::Results &after) {
    const auto old=result_data(before),current=result_data(after);Json result=Json::object();
    for(const auto &[name,value]:current.items()) if(value.is_number_unsigned())
        result[name]=value.get<std::uint64_t>()-old.at(name).get<std::uint64_t>();
    result["rounds"]=1;
    result["effective_healing"]=after.effective_healing-before.effective_healing;
    const auto resolved=result.at("resolved_projectiles").get<std::uint64_t>();
    result["projectile_accuracy"]=resolved?Json(double(result.at("projectile_hits").get<std::uint64_t>())/resolved):Json(nullptr);
    const auto hit_rounds=result.at("rounds_with_hit").get<std::uint64_t>();
    result["first_hit_seconds"]=hit_rounds?Json(result.at("first_hit_ticks").get<std::uint64_t>()*limits::step/hit_rounds):Json(nullptr);
    result["autonomous_controls"]=drill_controls(before,after);
    return result;
}
Json controls(const combat_ai::AutonomousControlDiagnostics &value,bool typed) {
    Json result{{"decisions",value.decisions},{"pitch_limit_decisions",value.pitch_limit_decisions},
        {"receipt_observations",value.receipt_observations},{"accepted_weapon_receipts",value.accepted_weapons},
        {"visible_hostile_decisions",value.visible_hostile_decisions},{"visible_friendly_decisions",value.visible_friendly_decisions},
        {"body_pitch_rad",moments(value.body_pitch)},{"value",moments(value.value)},
        {"behavior_log_probability",moments(value.behavior_log_probability)}};
    constexpr std::array axes{"look_yaw","look_pitch","move_forward","move_right"};
    for(unsigned i=0;i<axes.size();++i) result["controls"][axes[i]]={
        {"policy_mean",moments(value.policy_mean[i])},{"sampled_latent",moments(value.sampled_latent[i])},{"command",moments(value.command[i])}};
    constexpr std::array buttons{"jump","sprint","guard","use","release","mount","primary","secondary","quick",
                                  "right_bumper","left_bumper","both_bumpers","dismount","follow_route"};
    for(unsigned i=0;i<buttons.size();++i) if(value.available[i] || value.accepted[i]) result["buttons"][buttons[i]]={
        {"available",value.available[i]},{"requested",value.pressed[i]},{"accepted_receipts",value.accepted[i]},
        {typed?"request_logit":"score_magnitude_squared",moments(value.button_score[i])},{"press_probability",moments(value.button_probability[i])}};
    for(unsigned i=0;i<value.weapons.size();++i) if(value.weapons[i]) result["weapon_choices"][combat_ai::intent_names[i]]=value.weapons[i];
    for(unsigned i=0;i<2;++i) if(value.clock_period[i].count) result["recurrent_clocks"][std::to_string(i+2)]={
        {"period_decisions",moments(value.clock_period[i])},{"openness",moments(value.clock_openness[i])}};
    constexpr std::array semantic_names{"jump","sprint","guard","use","release","mount","primary","secondary","quick",
        "right_bumper","left_bumper","both_bumpers","dismount","follow_route","heal","ward","rune","sneak","vanish","bombard","thrust"};
    static_assert(semantic_names.size()==combat_ai::typed_requests);
    for(unsigned i=0;i<semantic_names.size();++i) if(value.semantic_available[i] || value.semantic_pressed[i] || value.semantic_accepted[i])
        result["semantic_requests"][semantic_names[i]]={{"available",value.semantic_available[i]},
            {"pressed",value.semantic_pressed[i]},{"accepted",value.semantic_accepted[i]},
            {"request_logit",moments(value.button_score[i])},{"press_probability",moments(value.button_probability[i])}};
    return result;
}
} // namespace

nlohmann::json ai_test_cell_report(const World &world) {
    const auto &drill = *world.combat_drill();
    const bool physical = world.combat_ai_controller() && world.combat_ai_controller()->autonomous();
    auto rows = nlohmann::json::array();
    for (const auto &lane : drill.lanes()) {
        auto row = result_data(lane.totals());
        row.update({{"class", lane.base}, {"drill", drill_skill_name(lane.skill)}, {"setup", drill_setup_name(lane.setup)},
                    {"initial_bearing_deg", lane.initial_bearing * 180 / std::numbers::pi},
                    {"elevation_delta_m", lane.elevation}});
        for (const auto setup : drill_setups)
            row["setups"][drill_setup_name(setup)] = result_data(lane.totals(setup));
        if (lane.ability.definition)
            row["current_ability"] = lane.ability.definition->id;
        const auto &slots = world.catalog().units.at(lane.base).extra_abilities;
        for (unsigned slot = 0; slot < slots.size(); ++slot) {
            const auto &score = lane.abilities[slot];
            if (score.rounds)
                row["abilities"][slots[slot]] = {{"rounds", score.rounds}, {"legal_decisions", score.opportunities},
                    {"choices", score.choices}, {"casts", score.casts}, {"outcomes", score.outcomes}};
        }
        row["scoreboard"] = result_data(lane.score());
        rows.push_back(std::move(row));
    }
    return {{"round", drill.round()}, {"seed", drill.seed()}, {"demonstrating", drill.demonstrating()},
            {"shaped", drill.shaped()}, {"setup", drill_setup_name(drill.setup())},
            {"alignment_measured", !physical}, {"projectile_threat_measured", !physical},
            {"target_sight_metric", physical ? "visible_scoring_contact" : "finite_aim_reference"},
            {"distractions", drill_distractions_name(drill.active_distractions())},
            {"lanes", std::move(rows)}};
}


nlohmann::json training_completed_round(const World &world) {
    const auto *drill=world.combat_drill();
    if(!drill || !drill->last_completed_round()) return nullptr;
    const auto &round=*drill->last_completed_round();Json lanes=Json::array();
    for(const auto &lane:round.lanes) {
        Json row{{"class",lane.base},{"skill",drill_skill_name(lane.skill)},{"setup",drill_setup_name(lane.setup)},
            {"initial_bearing_deg",lane.initial_bearing*180/std::numbers::pi},{"elevation_delta_m",lane.elevation},
            {"outcomes",result_delta(lane.before,lane.after)}};
        if(!lane.ability.empty()) row["ability"]={{"id",lane.ability},
            {"legal_offers",lane.ability_after.opportunities-lane.ability_before.opportunities},
            {"choices",lane.ability_after.choices-lane.ability_before.choices},
            {"casts",lane.ability_after.casts-lane.ability_before.casts},
            {"outcomes",lane.ability_after.outcomes-lane.ability_before.outcomes}};
        lanes.push_back(std::move(row));
    }
    return {{"round",round.round},{"start_tick",round.start_tick},{"end_tick",round.end_tick},
        {"demonstration",round.demonstration},{"environment",drill_distractions_name(round.distractions)},{"lanes",std::move(lanes)}};
}

nlohmann::json training_batch_metrics(const combat_ai::AutonomousBatchDiagnostics &batch) {
    Json result{{"sequence",batch.sequence},{"scheduled_tick",batch.scheduled_tick},{"completed_tick",batch.completed_tick},
        {"completed",batch.completed},{"accepted",batch.accepted},{"rejection_code",batch.rejection},{"wall_seconds",batch.wall_seconds},
        {"first_observation_tick",batch.first_tick},{"last_observation_tick",batch.last_tick},
        {"replay_records",batch.replay_records},{"newest_serial",batch.newest_serial},{"archived_outcome",batch.archived},
        {"source",batch.demonstration?"supervised_labels":"sampled_policy"},
        {"supervised_source",batch.supervised_source==1?"executed_demonstration":batch.supervised_source==2?"counterfactual_recovery":"none"},
        {"executed_demonstration_records",batch.executed_records},{"recovery_records",batch.recovery_records},
        {"label_events",batch.label_events},{"weapon_label_counts",batch.weapon_labels},{"trigger_label_counts",batch.trigger_labels},
        {"steering_sample_bucket",batch.steering_bucket},{"steering_label_counts_yaw_minus_plus_pitch_minus_plus",batch.steering_labels},
        {"first_second_supervised_steps",batch.early_supervised_steps},
        {"burn_in_steps",batch.burn_in_steps},{"learning_steps",batch.learning_steps},
        {"rewards",moments(batch.rewards)},{"behavior_log_probability",moments(batch.behavior_log_probability)},
        {"gpu_diagnostics_available",batch.gpu.valid}};
    if(batch.gpu.valid) {
        constexpr std::array names{"active_steps","mean_rho","min_rho","mean_log_importance_ratio","mean_value","mean_target",
            "mean_advantage","mean_value_loss","mean_policy_surrogate","mean_reward","positive_reward_steps","negative_reward_steps",
            "log_ratio_clamped_steps","max_abs_control_mean","mean_button_entropy","mean_current_log_probability",
            "demonstration_steps","mean_demonstration_loss"};
        static_assert(names.size()==combat_ai::autonomous_training_metrics);
        for(unsigned i=0;i<names.size();++i) result["gpu"][names[i]]=batch.gpu.values[i];
    }
    return result;
}

nlohmann::json training_learner_metrics(const combat_ai::Learner &learner) {
    const auto &stats=learner.stats();const auto progress=learner.training_progress();
    Json result{{"family",combat_ai::weight_set_name(learner.weight_set())},{"mode",combat_ai::mode_name(learner.mode())},
        {"backend",learner.device()},{"checkpoint_status",learner.checkpoint_status()},{"checkpoint_updates",learner.training_updates()},
        {"accepted_updates",stats.gpu_updates+stats.cpu_updates},{"gpu_updates",stats.gpu_updates},{"cpu_updates",stats.cpu_updates},
        {"rejected_updates",stats.rejected_updates},{"gpu_inferences",stats.gpu_inferences},{"cpu_inferences",stats.cpu_inferences},
        {"missed_inferences",stats.missed},{"episodes",stats.episodes},{"deaths",stats.deaths},{"delayed_rewards",stats.delayed_rewards},
        {"objective_archive_records",stats.objective_archive_records},{"objective_archive_evictions",stats.objective_archive_evictions}};
    const bool typed=combat_ai::combat_model(learner.weight_set()).typed_clocked();
    if(typed)
        result["training_protocol"]={{"version",2},{"optimizer","centered core Adam after Grokfast"},{"learning_rate",.0005},
            {"core_feature_mean_decay",.95},{"core_bias_compensation",true},{"core_clock_warmup_updates",16},
            {"positive_request_label_weight",1},{"negative_request_label_weight",.125}};
    for(unsigned role=0;role<combat_ai::classes;++role) {
        const auto &reward=stats.autonomous_rewards[role];
        result["classes"][learner.profiles()[role].base]={{"decisions",stats.decisions[role]},
            {"updates_this_launch",stats.updates[role]},{"checkpoint_updates",progress.updates[role]},
            {"demonstration_decisions",stats.demonstration_decisions[role]},{"recovery_labels",stats.recovery_labels[role]},
            {"demonstration_updates",stats.demonstration_updates[role]},
            {"learn",controls(stats.autonomous_controls[0][role],typed)},{"frozen",controls(stats.autonomous_controls[1][role],typed)},
            {"rewards",{{"calls",reward.calls},{"missing_records",reward.missing_records},{"clipped_calls",reward.clipped},
                {"requested_positive",reward.requested_positive},{"requested_negative",reward.requested_negative},
                {"applied_positive",reward.applied_positive},{"applied_negative",reward.applied_negative}}},
            {"last_submitted_batch",training_batch_metrics(stats.autonomous_batches[role])},
            {"last_completed_batch",training_batch_metrics(stats.autonomous_completed_batches[role])}};
    }
    return result;
}

nlohmann::json training_world_metrics(const World &world) {
    const auto &stats=world.stats();const auto &space=world.terrain().space();
    Json result{{"world_epoch",world.epoch()},{"map",world.terrain().recipe().id},{"seed",world.terrain().seed()},
        {"geometry",space.flat()?"flat":space.spherical()?"spherical":"hyperbolic"},{"curvature_radius_m",space.flat()?Json(nullptr):Json(space.radius())},
        {"simulation_tick",stats.ticks},{"simulation_seconds",world.time()},{"fast_forward",world.fast_forward()},
        {"miss_penalties_enabled",world.combat_miss_penalty},{"catalog_fingerprint",world.catalog().fingerprint},
        {"combat",{{"melee",stats.melee},{"shots",stats.shots},{"hits",stats.hits},{"heals",stats.heals},{"blade_contacts",stats.blade_contacts},
            {"bows_drawn",stats.bows_drawn},{"charged_shots",stats.charged_shots},{"judgments",stats.judgments},{"radiance_shots",stats.radiance_shots},
            {"arrows_missed",stats.projectile_arrows_missed},{"arrows_shielded",stats.projectile_arrows_shielded},
            {"magic_missed",stats.projectile_magic_missed},{"magic_expired",stats.projectile_magic_expired}}},
        {"overflows",{{"actors",stats.actor_overflow},{"projectiles",stats.projectile_overflow},{"effects",stats.effect_overflow},{"events",stats.event_overflow}}}};
    for(unsigned team=0;team<world.faction_count();++team)
        result["teams"][world.catalog().factions[team].id]=combat_ai::mode_name(world.combat_mode(team));
    const auto &sight=world.combat_sight_stats();
    result["sight"]={{"rays",sight.rays},{"late",sight.late},{"deferred",sight.deferred},{"refreshes",sight.refreshes},{"cpu_rays",sight.cpu_rays}};
    if(const auto *drill=world.combat_drill()) {
        result["test_cell"]=ai_test_cell_report(world);
        auto actors=Json::array();
        for(const auto &lane:drill->lanes()) {
            const auto *actor=world.inspect(lane.trainee),*target=world.inspect(lane.target);
            if(!actor) {actors.push_back(nullptr);continue;}
            Json value{{"class",lane.base},{"actor",actor->handle.ref},{"health",actor->values.health()},
                {"yaw_rad",actor->yaw},{"pitch_rad",actor->facing_pitch},{"weapon_phase",unsigned(actor->weapon.phase)},
                {"weapon_elapsed",actor->weapon.elapsed},{"cooldown",actor->cooldown},{"guard",actor->guard_raise},
                {"stamina",actor->values.stamina()},{"mana",actor->values.mana()},
                {"last_requested_triggers",actor->autonomous_outcome.triggers},
                {"last_accepted_triggers",actor->autonomous_outcome.accepted_triggers},
                {"last_weapon_accepted",actor->autonomous_outcome.weapon_accepted}};
            if(target) {value["target_range_m"]=space.dist(actor->position,target->position);value["target_health"]=target->values.health();}
            actors.push_back(std::move(value));
        }
        result["lane_actor_samples"]=std::move(actors);
    }
    if(const auto *match=world.arena_match()) {
        Json scores=Json::array();for(unsigned team=0;team<world.faction_count();++team) scores.push_back(match->score(team));
        const auto &rules=match->rules();
        result["arena"]={{"round",match->round()},{"complete",match->complete()},{"scores",std::move(scores)},
            {"rules",{{"fighters_per_team",rules.fighters_per_team},{"round_seconds",rules.round_seconds},
                {"lives_per_fighter",rules.lives_per_fighter},{"round_limit",rules.round_limit},{"respawn_seconds",rules.respawn_seconds},
                {"score_limit",rules.score_limit},{"kill_points",rules.kill_points},{"death_points",rules.death_points},
                {"survival_wins",rules.survival_wins},{"randomize_team_spawns",rules.randomize_team_spawns},{"control_points",rules.control_points}}}};
    }
    return result;
}

} // namespace curved

