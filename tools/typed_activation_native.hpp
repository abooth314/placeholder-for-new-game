#pragma once
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include "typed_activation_native_config.hpp"
#include "typed_focus_routing.hpp"
#include "typed_standardized_readout.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include "sim/autonomous_demonstration.hpp"
#include <algorithm>
#include <chrono>
#include <thread>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>

namespace curved::activation_lab_native {
namespace ai=combat_ai;
using Json=nlohmann::json;

// The bridge owns native actor memory and command admission. The supplied bank is
// the only policy evaluated. Waiting for readback keeps GPU latency out of game time.
class FrozenAdapter final : public ai::Compute {
public:
    FrozenAdapter(ai::Compute &backend,std::span<const float> weights,std::uint64_t revision,unsigned role,bool teacher_bow=false,FocusRouting routing=FocusRouting::None,std::span<const float> selector_weights={},bool experimental_siege=false,bool resident_selector=false,bool ignore_focus_marker=false,const activation_lab::StandardizedReadout *standardized=nullptr,std::string_view head_diagnostic={}):
        backend_(backend),weights_(weights),revision_(revision),role_(role),teacher_bow_(teacher_bow),routing_(routing),selector_weights_(selector_weights),experimental_siege_(experimental_siege),resident_selector_(resident_selector),ignore_focus_marker_(ignore_focus_marker),standardized_(standardized),head_diagnostic_(head_diagnostic) {}
    World *world=nullptr;Handle trainee{};
    unsigned visible=0,aligned=0;double rate_squared_error=0;
    unsigned reference_focus_rows=0,focus_agreements=0;std::array<unsigned,65> focus_choices{};
    double incoming_hidden_norm_sum=0,outgoing_hidden_norm_sum=0,memory_continuity_max_error=0;
    Json decision_trace=Json::array();
    std::array<float,2> first_reference{},first_model{};
    void begin_episode() { decisions=visible=aligned=reference_focus_rows=focus_agreements=0;focus_choices={};rate_squared_error=0;eligible={};requested={};first_reference={};first_model={};expected_memory_={};selector_memory_={};incoming_hidden_norm_sum=outgoing_hidden_norm_sum=memory_continuity_max_error=0;decision_trace=Json::array(); }
    unsigned decisions=0;
    std::array<unsigned,ai::typed_requests> eligible{},requested{};
    bool external_typed_inference_only_supported() const override {return true;}
    std::string_view device() const override {return standardized_?"Activation lab GPU backbone with CPU standardized heads":"Activation lab on-policy Frozen GPU";}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override {
        throw std::runtime_error("Unexpected legacy policy inference in reduced native trial");
    }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override {return ai::Poll::Failed;}
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>) override {
        throw std::runtime_error("Training in reduced native Frozen trial");
    }
    ai::Poll read_training(ai::Weights &) override {return ai::Poll::Failed;}
    bool submit_autonomous_training(std::span<const float>,const ai::AutonomousSequence &,unsigned,std::uint64_t) override {
        throw std::runtime_error("Training in reduced native Frozen trial");
    }
    bool submit_autonomous_training_batch(std::span<const float>,std::span<const ai::AutonomousSequence>,unsigned,std::uint64_t) override {
        throw std::runtime_error("Training batch in reduced native Frozen trial");
    }
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> inputs) override {
        if(banks.empty()||!banks[0].externally_backed||banks[0].models||banks[0].expanded)
            throw std::runtime_error("Native adapter requires explicit external empty bank descriptor");
        if(inputs.size()!=1 || inputs.front().model!=role_ || pending_) throw std::runtime_error("Unexpected native activation-lab batch");
        if(!decisions && std::ranges::any_of(inputs.front().memory,[](float x){return x!=0;}))
            throw std::runtime_error("Native episode started with live recurrent memory");
        double hidden_squared=0;for(unsigned i=0;i<inputs.front().memory.size();++i){const float value=inputs.front().memory[i];if(!std::isfinite(value))throw std::runtime_error("Nonfinite incoming native memory");
            memory_continuity_max_error=std::max(memory_continuity_max_error,double(std::abs(value-expected_memory_[i])));if(i<2*ai::typed_width)hidden_squared+=double(value)*value;}
        if(memory_continuity_max_error!=0)throw std::runtime_error("Native recurrent memory differs from previous model output");
        incoming_hidden_norm_sum+=std::sqrt(hidden_squared);last_incoming_hidden_norm_=std::sqrt(hidden_squared);
        mask_=ai::typed_request_mask(inputs.front().observation);
        observation_=inputs.front().observation;
        if(routing_!=FocusRouting::None)original_input_=inputs.front();
        auto selector_input=inputs.front();
        if(!selector_weights_.empty()){selector_input.memory=selector_memory_;if(resident_selector_)selector_input.model+=ai::classes;}
        if(ignore_focus_marker_)for(auto &object:selector_input.observation.typed.objects)object.current_focus=0;
        if(!backend_.submit_autonomous_weights_inference(selector_weights_.empty()?weights_:selector_weights_,selector_weights_.empty()||resident_selector_?revision_:++switch_revision_,std::span(&selector_input,1)))
            throw std::runtime_error("Could not submit reduced raw-bank native inference");
        pending_=true;return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> outputs) override {
        if(!pending_ || outputs.size()!=1) throw std::runtime_error("Unexpected native inference readback");
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        auto result=backend_.read_autonomous_inference(outputs);
        while(result==ai::Poll::Busy && std::chrono::steady_clock::now()<deadline) {
            std::this_thread::yield();result=backend_.read_autonomous_inference(outputs);
        }
        if(result!=ai::Poll::Ready || !outputs.front().typed_clocked) throw std::runtime_error("Reduced native readback failed");
        unsigned routing_focus=ai::autonomous_none;
        if(routing_!=FocusRouting::None) {
            const auto selector=outputs.front();
            if(!selector_weights_.empty())selector_memory_=selector.memory;
            routing_focus=static_cast<unsigned>(std::max_element(selector.focus_logits.begin(),selector.focus_logits.end())-selector.focus_logits.begin());
            auto routed=original_input_;
            if(routing_==FocusRouting::Canonical)routed.observation=focus_canonical_observation(observation_,routing_focus);
            if(!backend_.submit_autonomous_weights_inference(weights_,selector_weights_.empty()||resident_selector_?revision_:++switch_revision_,std::span(&routed,1)))throw std::runtime_error("Focus routing inference rejected");
            deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
            do {result=backend_.read_autonomous_inference(outputs);if(result==ai::Poll::Busy)std::this_thread::yield();}
            while(result==ai::Poll::Busy&&std::chrono::steady_clock::now()<deadline);
            if(result!=ai::Poll::Ready||!outputs.front().typed_clocked)throw std::runtime_error("Focus routing readback failed");
            if(routing_==FocusRouting::Peek&&selector_weights_.empty()&&(outputs.front().heads!=selector.heads||outputs.front().memory!=selector.memory||
                outputs.front().request_logits!=selector.request_logits||outputs.front().focus_logits!=selector.focus_logits||outputs.front().goal_logits!=selector.goal_logits))
                throw std::runtime_error("Repeated unmodified inference changed policy output");
            // Both pointers stay in the original native slot coordinates. The
            // peek's recurrent output is discarded; only control-pass memory
            // advances. No teacher label participates in this choice.
            outputs.front().focus_logits=selector.focus_logits;outputs.front().goal_logits=selector.goal_logits;
        }
        if(standardized_){std::array<float,activation_lab::StandardizedReadout::width> features{};
            deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
            do{result=backend_.read_autonomous_readout_features(features);if(result==ai::Poll::Busy)std::this_thread::yield();}
            while(result==ai::Poll::Busy&&std::chrono::steady_clock::now()<deadline);
            if(result!=ai::Poll::Ready)throw std::runtime_error("Standardized native GPU feature readback failed");
            standardized_->apply(features,outputs.front());}
        const auto model_look=outputs.front().heads[0];
        const float model_primary=outputs.front().request_logits[ai::AutoPrimary],model_release=outputs.front().request_logits[ai::AutoRelease];
        std::array<float,2> reference_rate{};unsigned reference_focus=ai::autonomous_none;
        if(world){const auto *actor=world->inspect(trainee);if(!actor)throw std::runtime_error("Lost native trainee");
            const auto &attack=world->catalog().attacks.at(world->catalog().units.at(actor->base).attack);
            const auto teacher=autonomous_demonstration(observation_,world->terrain().space(),actor->position,attack,AutonomousExercise::Combat,experimental_siege_);
            const float rate=observation_.self[ai::AutoLookRateLimit];
            const std::array<float,2> model{rate*std::tanh(outputs.front().heads[0].real()),rate*std::tanh(outputs.front().heads[0].imag())};
            const std::array<float,2> reference{teacher.look.real(),teacher.look.imag()};
            reference_rate=reference;reference_focus=teacher.focus_index;
            if(!decisions){first_reference=reference;first_model=model;}
            if(teacher.focus_index<64){++visible;aligned+=std::abs(reference[0])<=.105f&&std::abs(reference[1])<=.105f;
                for(unsigned a=0;a<2;++a)rate_squared_error+=double(model[a]-reference[a])*(model[a]-reference[a]);}
            if(teacher_bow_){ai::AutonomousBehavior label;ai::typed_teaching_behavior(observation_,teacher,false,label);
                for(unsigned i=0;i<ai::typed_requests;++i)outputs.front().request_logits[i]=(label.semantic_requests&(1U<<i))?20.f:-20.f;
                outputs.front().focus_logits.fill(-20);outputs.front().focus_logits[label.focus]=20;}
            if(!head_diagnostic_.empty()) {
                // Counterfactual outputs only. Selection and both neural
                // evaluations retain the original model inputs and memory.
                const auto context=focus_context_observation(observation_,routing_focus,false);
                const auto selected_teacher=autonomous_demonstration(context,world->terrain().space(),actor->position,attack,AutonomousExercise::Combat,experimental_siege_);
                ai::AutonomousBehavior label;ai::typed_teaching_behavior(observation_,selected_teacher,false,label);
                if(head_diagnostic_=="aim"||head_diagnostic_=="both")outputs.front().heads[0]={label.controls[0],label.controls[1]};
                if(head_diagnostic_=="requests"||head_diagnostic_=="both")
                    for(unsigned i=0;i<ai::typed_requests;++i)outputs.front().request_logits[i]=(label.semantic_requests&(1U<<i))?20.f:-20.f;
            }
        }
        for(unsigned i=0;i<ai::typed_requests;++i) if(mask_&(1U<<i)) {
            ++eligible[i];
            if(outputs.front().request_logits[i]>0.f) ++requested[i];
        }
        expected_memory_=outputs.front().memory;double hidden_squared=0;for(unsigned i=0;i<2*ai::typed_width;++i)hidden_squared+=double(expected_memory_[i])*expected_memory_[i];outgoing_hidden_norm_sum+=std::sqrt(hidden_squared);
        const unsigned model_focus=static_cast<unsigned>(std::max_element(outputs.front().focus_logits.begin(),outputs.front().focus_logits.end())-outputs.front().focus_logits.begin());
        ++focus_choices[model_focus];if(reference_focus<64){++reference_focus_rows;focus_agreements+=model_focus==reference_focus;}
        decision_trace.push_back({{"decision",decisions},{"pitch",observation_.self[ai::AutoPitch]},{"draw_elapsed",observation_.self[ai::AutoDraw]},
            {"weapon_phase",observation_.self[ai::AutoAbilityBegin+25]},{"eligible_mask",mask_},{"primary_logit",outputs.front().request_logits[ai::AutoPrimary]},
            {"release_logit",outputs.front().request_logits[ai::AutoRelease]},{"incoming_hidden_norm",last_incoming_hidden_norm_},{"outgoing_hidden_norm",std::sqrt(hidden_squared)},
            {"reference_rate",reference_rate},{"reference_focus",reference_focus},{"model_focus_argmax",model_focus},{"routing_selected_original_slot",routing_focus},
            {"executed_output_fnv1a64_decimal",std::to_string(output_signature(outputs.front()))},
            {"look_rate",{observation_.self[ai::AutoLookRateLimit]*std::tanh(outputs.front().heads[0].real()),observation_.self[ai::AutoLookRateLimit]*std::tanh(outputs.front().heads[0].imag())}}});
        if(!head_diagnostic_.empty())decision_trace.back()["model_before_head_intervention"]={
            {"primary_logit",model_primary},{"release_logit",model_release},
            {"look_rate",{observation_.self[ai::AutoLookRateLimit]*std::tanh(model_look.real()),observation_.self[ai::AutoLookRateLimit]*std::tanh(model_look.imag())}}};
        ++decisions;pending_=false;return ai::Poll::Ready;
    }
private:
    ai::Compute &backend_;
    std::span<const float> weights_;
    std::uint64_t revision_;
    unsigned role_,mask_=0;
    bool pending_=false;
    bool teacher_bow_=false;
    FocusRouting routing_=FocusRouting::None;
    ai::AutonomousInput original_input_{};
    std::span<const float> selector_weights_;
    ai::AutonomousMemory selector_memory_{};
    std::uint64_t switch_revision_=1000000;
    bool experimental_siege_=false;
    bool resident_selector_=false;
    bool ignore_focus_marker_=false;
    const activation_lab::StandardizedReadout *standardized_=nullptr;
    std::string_view head_diagnostic_;
    ai::AutonomousObservation observation_{};
    ai::AutonomousMemory expected_memory_{};double last_incoming_hidden_norm_=0;
};

inline Json actor_snapshot(const World &world,Handle handle) {
    const auto *actor=world.inspect(handle);
    if(!actor) return nullptr;
    Json pools=Json::object();
    constexpr std::array names{"health","mana","stamina","rage","focus","energy"};
    for(unsigned i=0;i<pool_values.size();++i) {
        const auto &pool=pool_values[i];
        if(actor->values.has_pool(pool.current))
            pools[names[i]]={{"current",actor->values.effective(pool.current)},{"capacity",actor->values.effective(pool.capacity)}};
    }
    return {{"identity",handle.ref},{"alive",actor->values.alive()},{"pools",std::move(pools)},
        {"position",{actor->position.t,actor->position.x,actor->position.y,actor->position.z}},
        {"yaw",actor->yaw},{"pitch",actor->facing_pitch}};
}
inline Json scores(const CombatDrill::Results &r) {
    return {{"attempts",r.attempts},{"hits",r.hits},{"decisions",r.decisions},{"aligned",r.aligned},
        {"rounds",r.rounds},{"rounds_with_hit",r.rounds_with_hit},{"sum_first_hit_ticks",r.first_hit_ticks},
        {"resolved_projectiles",r.resolved_projectiles},{"projectile_hits",r.projectile_hits},
        {"heals",r.heals},{"effective_healing",r.effective_healing},{"rounds_with_heal",r.rounds_with_heal},
        {"sum_first_heal_ticks",r.first_heal_ticks},{"primary_choices",r.primary_choices},
        {"secondary_choices",r.secondary_choices},{"release_choices",r.release_choices},
        {"judgments",r.judgments},{"sneaks",r.sneaks},{"openings",r.openings},{"vanishes",r.vanishes},
        {"acquisitions",r.acquisitions},{"targets_seen",r.targets_seen},{"sum_acquisition_ticks",r.acquisition_ticks},
        {"native_receipts",r.native_receipts},{"accepted_weapon_receipts",r.accepted_weapon_receipts},
        {"autonomous_commands",r.autonomous_commands},{"pitch_limit_decisions",r.pitch_limit_decisions},
        {"control_sum",r.control_sum},{"control_squared_sum",r.control_squared}};
}
inline Json evaluate(const std::filesystem::path &root,unsigned role,ai::Compute &reduced,
                     std::span<const float> raw_weights,std::uint64_t revision,unsigned seed_count=4,std::uint32_t first_seed=784901U,std::string_view scenario="foundation",bool direct_lstm_output=false,bool lstm_only=false,bool teacher_bow=false,std::function<void(unsigned)> progress={},bool corrective_starts=false,bool full_stack=false,FocusRouting routing=FocusRouting::None,std::span<const float> selector_weights={},bool experimental_siege=false,bool resident_selector=false,bool ignore_focus_marker=false,const activation_lab::StandardizedReadout *standardized=nullptr,std::string_view head_diagnostic={},const ai::TypedGraph *lab_graph=nullptr,ai::TypedControlOptions typed_controls={}) {
    ai::validate_typed_control_options(typed_controls);
    constexpr std::array units{"core:swordsman","core:archer","core:cleric","core:arcanist","core:catapult","core:oathkeeper","core:infiltrator"};
    if(lab_graph) {
        ai::validate_typed_lab_graph(*lab_graph);
        // Reuse the existing role/seed/episode gates, then check the explicit
        // fixed-cadence graph instead of pretending a two-stage bank is full.
        validate_configuration(role,seed_count,first_seed,ai::TypedReducedLayout::real_parameters,false,false,false,false);
        if(raw_weights.size()!=2*lab_graph->parameters || direct_lstm_output || lstm_only || full_stack ||
           experimental_siege || teacher_bow || standardized || !head_diagnostic.empty() || !selector_weights.empty())
            throw std::invalid_argument("Staged retention requires one unassisted fixed-cadence lab bank");
    }else validate_configuration(role,seed_count,first_seed,raw_weights.size(),direct_lstm_output,lstm_only,full_stack,experimental_siege);
    const auto setup=scenario_configuration(scenario);
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");author_combat_drill(catalog);
    if(resident_selector&&selector_weights.empty())throw std::invalid_argument("Resident selector requires a separate frozen bank");
    if(ignore_focus_marker&&selector_weights.empty())throw std::invalid_argument("Focus-marker ablation requires a separate selector");
    if(standardized&&(!full_stack||teacher_bow))throw std::invalid_argument("Standardized heads require a full frozen unassisted policy");
    if(!head_diagnostic.empty()&&((head_diagnostic!="aim"&&head_diagnostic!="requests"&&head_diagnostic!="both")||role!=1||routing!=FocusRouting::Canonical||!selector_weights.empty()||teacher_bow||standardized||!constant_focus_query(raw_weights,full_stack?ai::typed_graph:ai::reduced_graph(direct_lstm_output,lstm_only))))
        throw std::invalid_argument("Head diagnostics require canonical Archer control and a verified constant same-bank query");
    auto adapter=std::make_unique<FrozenAdapter>(reduced,raw_weights,revision,role,teacher_bow,routing,selector_weights,experimental_siege,resident_selector,ignore_focus_marker,standardized,head_diagnostic);
    auto *observer=adapter.get();
    ai::LearnerOptions learner_options;learner_options.weights=ai::WeightSet::AutonomousTypedClocked;
    learner_options.external_typed_inference_only=true;learner_options.typed_controls=typed_controls;
    ai::Learner bridge(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(adapter),learner_options);
    bridge.mode(ai::Mode::Frozen);
    Json episodes=Json::array();
    CombatDrill::Results total{};
    unsigned hostile_damage_rounds=0,hostile_damage_events=0,hostile_kills=0;double hostile_damage=0;
    for(unsigned i=0;i<seed_count;++i) {
        CombatDrillOptions options;options.classes={units[role]};options.copies=1;
        options.seed=0x80000000U | (first_seed+i);options.setup=DrillSetup::Level;options.targets=setup.moving?DrillTargets::Moving:DrillTargets::Stationary;
        options.distractions=setup.contacts?DrillDistractions::Contacts:DrillDistractions::Off;
        options.shaped=false;options.lesson_levels={setup.lesson_level};options.supervised_demonstration=false;
        options.experimental_siege=experimental_siege;
        auto map=combat_drill_recipe(catalog.factions.size(),options);map.generate_scenery=false;
        Terrain terrain(map,options.seed,128,49);
        World world(catalog,terrain,false,48,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;world.set_relation(0,1,-1,true);
        observer->begin_episode();
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&bridge,modes);world.start_combat_drill(options);world.set_fast_forward(true);
        const auto &initial=world.combat_drill()->lanes().front();
        const auto trainee=initial.trainee,target=initial.target;
        if(setup.freeze_target&&!world.add_modifier(target,{"lab:stationary-target",Value::MoveSpeed,0,0}))
            throw std::runtime_error("Could not apply stationary-target drill modifier");
        Json preparation=nullptr;
        if(corrective_starts){world.attach_combat_ai(nullptr);bridge.end_world();world.ai=false;const auto *actor=world.inspect(trainee);if(!actor||!world.possess(trainee))throw std::runtime_error("Corrective native possession failed");
            PlayerIntent command;command.facing=true;command.facing_yaw=actor->yaw+(i%4<2?-.55:.55);command.facing_pitch=(i%2?-.55:.55);
            for(unsigned tick=0;tick<18;++tick){world.player_intent(command);world.step();}
            actor=world.inspect(trainee);if(!actor||std::abs(std::remainder(actor->yaw-command.facing_yaw,2*std::acos(-1.)))>1e-5||std::abs(actor->facing_pitch-command.facing_pitch)>1e-5)
                throw std::runtime_error("Native corrective pose was not admitted");
            preparation={{"method","public possess/player_intent/release; no observation or Actor edits"},{"ticks",18},{"requested_yaw",command.facing_yaw},{"requested_pitch",command.facing_pitch}};
            world.release();world.ai=true;world.attach_combat_ai(&bridge,modes);}
        const auto evaluation_begin=world.stats().ticks;
        auto target_previous=world.inspect(target)->position;
        double target_path=0,target_peak_speed=0;unsigned target_moving_ticks=0;
        observer->world=&world;observer->trainee=trainee;
        auto actor_start=actor_snapshot(world,trainee),target_start=actor_snapshot(world,target);
        const auto other_enemy=initial.other_enemy.actor,ally=initial.ally.actor;
        const auto other_enemy_start=actor_snapshot(world,other_enemy),ally_start=actor_snapshot(world,ally);
        struct Damage {std::array<double,4> applied{};std::array<unsigned,4> events{},kills{};double incoming=0,unclassified=0;unsigned unknown_events=0;};
        auto damage=std::make_shared<Damage>();const std::array victims{target,other_enemy,ally,trainee};
        world.observe_actor_damage([damage,victims,source=trainee.ref](const ActorDamage &event){
            if(event.victim.ref==source)damage->incoming+=event.applied;
            if(event.attacker!=source)return;
            for(unsigned i=0;i<victims.size();++i)if(victims[i]&&event.victim==victims[i]){damage->applied[i]+=event.applied;++damage->events[i];damage->kills[i]+=event.lethal;return;}
            damage->unclassified+=event.applied;++damage->unknown_events;
        });
        // Stay within this drill round; crossing tick240 replaces lane actors.
        while(world.stats().ticks<240) {
            if(world.combat_drill()->demonstrating()) throw std::runtime_error("Teacher entered reduced native trial");
            world.step();
            if(const auto *observed=world.inspect(target)) {
                const double distance=world.terrain().space().dist(target_previous,observed->position);
                target_path+=distance;target_previous=observed->position;
                target_peak_speed=std::max(target_peak_speed,observed->values.velocity);
                target_moving_ticks+=distance>1e-5;
            }
        }
        const auto &lane=world.combat_drill()->lanes().front();
        const auto score=lane.totals();total+=score;
        const double applied_hostile=damage->applied[0]+damage->applied[1];
        hostile_damage_rounds+=applied_hostile>0;hostile_damage+=applied_hostile;
        hostile_damage_events+=damage->events[0]+damage->events[1];hostile_kills+=damage->kills[0]+damage->kills[1];
        if(setup.moving&&lane.skill==DrillSkill::Tracking&&target_path<.5)
            throw std::runtime_error("Tracking trial failed its physical target-motion requirement");
        if(setup.freeze_target&&target_path>.05)
            throw std::runtime_error("Stationary-target intervention failed its physical motion limit");
        if(observer->decisions!=(240-evaluation_begin)/3 || bridge.stats().missed || bridge.stats().cpu_inferences ||
           bridge.stats().rejected_updates || bridge.training_updates())
            throw std::runtime_error("Incomplete independent reduced native trial");
        Json abilities=Json::array();
        for(unsigned slot=0;slot<lane.abilities.size();++slot) {
            const auto &a=lane.abilities[slot];
            abilities.push_back({{"slot",slot},{"opportunities",a.opportunities},{"choices",a.choices},
                {"casts",a.casts},{"outcomes",a.outcomes},{"rounds",a.rounds}});
        }
        episodes.push_back({{"seed",options.seed},{"ticks",world.stats().ticks},{"evaluation_ticks",world.stats().ticks-evaluation_begin},{"pose_preparation",preparation},{"reduced_decisions",observer->decisions},
            {"steering_observer",{{"visible_decisions",observer->visible},{"inside_firing_tolerance",observer->aligned},
                {"rate_source",head_diagnostic.empty()?"executed neural steering":"neural steering before the explicit head intervention; executed rates are in decision_trace"},
                {"time_inside_tolerance_seconds",.1*observer->aligned},{"first_teacher_rate",observer->first_reference},{"first_model_rate",observer->first_model},
                {"model_rate_rmse_rad_s",observer->visible?Json(std::sqrt(observer->rate_squared_error/(2*observer->visible))):Json(nullptr)}}},
            {"focus_observer",{{"reference_rows",observer->reference_focus_rows},{"agreements",observer->focus_agreements},{"argmax_choices_by_slot",observer->focus_choices},
                {"scope","output pointer argmax; native admission remains authoritative"}}},
            {"recurrent_continuity",{{"max_absolute_error",observer->memory_continuity_max_error},{"mean_incoming_hidden_norm",observer->incoming_hidden_norm_sum/observer->decisions},
                {"mean_outgoing_hidden_norm",observer->outgoing_hidden_norm_sum/observer->decisions}}},{"decision_trace",observer->decision_trace},
            {"target_motion",{{"path_metres",target_path},{"peak_speed_m_s",target_peak_speed},{"moving_ticks",target_moving_ticks}}},
            {"physical_outcomes",{{"scope","trainee-origin committed health damage; initial primary enemy, other enemy, ally and self"},
                {"victim_ids",{target.ref,other_enemy.ref,ally.ref,trainee.ref}},{"applied_damage",damage->applied},{"damage_events",damage->events},{"kills",damage->kills},
                {"hostile_applied_damage",applied_hostile},{"incoming_applied_damage",damage->incoming},{"unclassified_applied_damage",damage->unclassified},{"unclassified_events",damage->unknown_events}}},
            {"global_world_counts",{{"scope","whole fixture, including any other actor actions"},{"shots",world.stats().shots},{"hits",world.stats().hits},
                {"melee",world.stats().melee},{"heals",world.stats().heals},{"arrow_misses",world.stats().projectile_arrows_missed},
                {"arrow_shields",world.stats().projectile_arrows_shielded},{"magic_misses",world.stats().projectile_magic_missed},{"magic_expired",world.stats().projectile_magic_expired}}},
            {"skill",drill_skill_name(lane.skill)},{"native",scores(score)},{"abilities",std::move(abilities)},
            {"eligible_by_typed_request",observer->eligible},{"eligible_positive_logit_by_typed_request",observer->requested},
            {"trainee_start",actor_start},{"trainee_end_same_identity",actor_snapshot(world,trainee)},
            {"target_start",target_start},{"target_end_same_identity",actor_snapshot(world,target)}});
        episodes.back()["other_enemy_start"]=other_enemy_start;episodes.back()["other_enemy_end"]=actor_snapshot(world,other_enemy);
        episodes.back()["ally_start"]=ally_start;episodes.back()["ally_end"]=actor_snapshot(world,ally);
        world.attach_combat_ai(nullptr);bridge.end_world();observer->world=nullptr;
        if(progress)progress(i+1);
    }
    Json result={{"controller",!head_diagnostic.empty()?"diagnostic Frozen backbone with explicit expert output intervention; learned selection unchanged":teacher_bow?"diagnostic model steering with teacher bow/focus":standardized?"assistance-free Frozen GPU backbone with CPU standardized output heads":"on-policy assistance-free Frozen raw-bank GPU"},{"full_stack",full_stack},{"external_typed_inference_only",true},{"bridge_local_weight_floats",bridge.local_weight_float_count()},
        {"class_index",role},{"unit",units[role]},{"revision",revision},{"lesson_level",setup.lesson_level},
        {"focus_routing",routing==FocusRouting::Canonical?"learned original-slot pointers; second control pass sees selected object at slot0":routing==FocusRouting::Peek?"two identical passes; byte-exact control":"ordinary single pass"},
        {"discarded_peek_memory",routing!=FocusRouting::None},{"inferences_per_decision",routing==FocusRouting::None?1:2},
        {"separate_frozen_selector",!selector_weights.empty()},{"selector_recurrent_state","separate and reset per episode when separate selector is supplied; otherwise original incoming control state"},
        {"resident_selector_cache",resident_selector},{"selector_compute_bank_key",resident_selector?role+ai::classes:role},{"physical_role_index",role},
        {"selector_current_focus_marker_removed",ignore_focus_marker},
        {"underlying_raw_bank_real_parameters",raw_weights.size()+selector_weights.size()},
        {"total_real_parameters",raw_weights.size()+selector_weights.size()+(standardized?standardized->heads.size()*(standardized->width+1):0)},
        {"cpu_standardized_output_heads",standardized!=nullptr},{"extra_learned_readout_parameters",standardized?standardized->heads.size()*(standardized->width+1):0},
        {"extra_fixed_normalization_constants",standardized?2*standardized->width:0},
        {"experimental_siege",experimental_siege},{"siege_scoring",experimental_siege?"Use committed hostile damage, not the humanoid projectile hit counters":"not applicable"},
        {"scenario",scenario},{"evaluation_seed_count",seed_count},{"stationary_target_intervention",setup.freeze_target},
        {"scenario_coverage",{{"moving_targets",setup.moving},{"injured_ally_for_capable_healers",setup.contacts},
            {"class_ability_scenarios",false},{"enemy_fire",false},{"navigation",false},
            {"note","Unoffered actions are unmeasured, not failed skills; no defensive/live-fire or navigation trial"}}},
        {"teacher_enabled",teacher_bow||!head_diagnostic.empty()},{"teacher_bow_and_focus_only",teacher_bow},{"steering_from_model",head_diagnostic!="aim"&&head_diagnostic!="both"},
        {"head_diagnostic",head_diagnostic},{"selection_from_model",!teacher_bow},
        {"corrective_initial_poses",corrective_starts},{"initial_pose_protocol",corrective_starts?"balanced +/-0.55rad yaw offsets and body pitch through native player control":setup.lesson_level?"matched normal level-three spawn":"normal level-zero spawn"},
        {"competency_qualification",!teacher_bow&&head_diagnostic.empty()},{"updates",bridge.training_updates()},{"episodes",std::move(episodes)},{"totals",scores(total)},
        {"physical_totals",{{"rounds_with_hostile_applied_damage",hostile_damage_rounds},{"hostile_applied_damage",hostile_damage},
            {"hostile_damage_events",hostile_damage_events},{"hostile_kills",hostile_kills}}}};
    if(typed_controls.body_idle_radius>0.f)result["body_control_decoder"]={{"id","idle-shifted-radial-tanh-v1"},{"body_idle_radius",typed_controls.body_idle_radius}};
    return result;
}
} // namespace curved::activation_lab_native
