#include "ai/combat_learner.hpp"
#include "ai/typed_activation_dataset.hpp"
#include "ai/typed_policy.hpp"
#include "app/typed_gpu.hpp"
#include "typed_activation_native_config.hpp"
#include "typed_focus_routing.hpp"
#include "sim/autonomous_demonstration.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
#include <nlohmann/json.hpp>

using namespace curved;
namespace ai=curved::combat_ai;
namespace data=ai::activation_dataset;
namespace fs=std::filesystem;
using Json=nlohmann::json;

namespace {
constexpr std::array units{"core:swordsman","core:archer","core:cleric","core:arcanist",
                           "core:catapult","core:oathkeeper","core:infiltrator"};
class Teacher final : public ai::Compute {
public:
    World *world=nullptr;
    std::vector<data::Record> records;
    unsigned role=1,episode=0;bool perturb_controls=false,motion_audit=false,experimental_siege=false;unsigned perturb_decisions=0;
    Json target_motion_trace=Json::array();
    std::uint32_t actual_seed=0;
    unsigned goal_age=ai::autonomous_goal_period;
    std::uint64_t goal_id=0;
    std::unique_ptr<ai::Compute> behavior;
    std::vector<float> behavior_weights;
    std::vector<float> selector_weights;
    ai::AutonomousOutput selector_output{};
    ai::AutonomousMemory selector_memory{};
    unsigned selector_decisions=0,conditional_label_rows=0;bool same_bank_focus=false;
    bool conditional_focus() const {return same_bank_focus||!selector_weights.empty();}
    Json conditional_focus_trace=Json::array();
    Json executed_output_trace=Json::array();
    unsigned behavior_decisions=0;double behavior_label_latent_squared_error=0;
    double behavior_memory_continuity_max_error=0;
    void begin_behavior_episode(){expected_behavior_memory_={};selector_memory={};}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>) override {
        throw std::runtime_error("Teacher collector requested a weight update");
    }
    bool submit_autonomous_training_batch(std::span<const float>,std::span<const ai::AutonomousSequence>,
                                         unsigned,std::uint64_t) override {
        throw std::runtime_error("Teacher collector requested autonomous training");
    }
    bool submit_autonomous_training(std::span<const float>,const ai::AutonomousSequence &,unsigned,std::uint64_t) override {
        throw std::runtime_error("Teacher collector requested autonomous training");
    }
    ai::Poll read_training(ai::Weights &) override { return ai::Poll::Failed; }
    std::string_view device() const override { return behavior?behavior->device():"Native teacher data collection"; }
    bool submit_autonomous_inference(std::span<const ai::ModelBank>,std::span<const ai::AutonomousInput> batch) override {
        if(!world || pending || batch.size()!=1 || batch.front().model%ai::classes!=role)
            throw std::runtime_error("Unexpected native trainee or inference cadence");
        if(behavior)for(unsigned i=0;i<expected_behavior_memory_.size();++i){const float value=batch.front().memory[i];
            if(!std::isfinite(value))throw std::runtime_error("Nonfinite corrective incoming memory");
            behavior_memory_continuity_max_error=std::max(behavior_memory_continuity_max_error,double(std::abs(value-expected_behavior_memory_[i])));
            if(behavior_memory_continuity_max_error!=0)throw std::runtime_error("Corrective model memory was not retained through native control");}
        const auto &obs=batch.front().observation;
        const auto &lane=world->combat_drill()->lanes().front();
        const auto *actor=world->inspect(lane.trainee);
        if(!actor || actor->base!=units[role]) throw std::runtime_error("Native lane class mismatch");
        const auto &attack=world->catalog().attacks.at(world->catalog().units.at(actor->base).attack);
        auto label_context=obs;unsigned model_focus=ai::autonomous_none;
        if(conditional_focus()) {
            auto selector_input=batch.front();
            if(!same_bank_focus){selector_input.model=role+ai::classes;selector_input.memory=selector_memory;}
            const auto &selection_weights=same_bank_focus?behavior_weights:selector_weights;
            if(!behavior->submit_autonomous_weights_inference(selection_weights,1,std::span(&selector_input,1)))throw std::runtime_error("Conditional selector inference rejected");
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);auto result=behavior->read_autonomous_inference(std::span(&selector_output,1));
            while(result==ai::Poll::Busy&&std::chrono::steady_clock::now()<deadline){std::this_thread::yield();result=behavior->read_autonomous_inference(std::span(&selector_output,1));}
            if(result!=ai::Poll::Ready||!selector_output.typed_clocked)throw std::runtime_error("Conditional selector readback failed");
            if(!same_bank_focus)selector_memory=selector_output.memory;
            ++selector_decisions;
            model_focus=static_cast<unsigned>(std::max_element(selector_output.focus_logits.begin(),selector_output.focus_logits.end())-selector_output.focus_logits.begin());
            // Label generation only: retain the model's chosen actor in its
            // original slot. Neither this context nor the teacher's actions
            // are supplied to either executing neural network.
            label_context=activation_lab_native::focus_context_observation(obs,model_focus,false);
        }
        auto action=autonomous_demonstration(label_context,world->terrain().space(),actor->position,attack,AutonomousExercise::Combat,experimental_siege);
        if(conditional_focus())action.focus_index=model_focus;
        const auto eligible=[&](unsigned index,unsigned channel) {
            return index<ai::autonomous_objects && obs.objects[index][ai::AutoPresent]>0 && obs.objects[index][channel]>0;
        };
        unsigned retained=ai::autonomous_none;
        for(unsigned i=0;goal_id && i<ai::autonomous_objects;++i)
            if(eligible(i,ai::AutoGoalEligible) && goal_id==obs.typed.objects[i].identity) { retained=i;break; }
        const bool choose_goal=goal_age>=ai::autonomous_goal_period || (goal_id && retained==ai::autonomous_none);
        if(!eligible(action.focus_index,ai::AutoFocusEligible)) action.focus_index=ai::autonomous_none;
        if(!eligible(action.goal_index,ai::AutoGoalEligible)) action.goal_index=ai::autonomous_none;
        if(!choose_goal) action.goal_index=retained;
        if(choose_goal) goal_age=0;
        ++goal_age;
        goal_id=action.goal_index<ai::autonomous_objects?obs.typed.objects[action.goal_index].identity:0;
        auto &r=records.emplace_back();
        r.observation=obs;r.episode=episode;r.seed=actual_seed;r.role=role;
        r.decision=static_cast<unsigned>(records.size()-1)-episode*data::decisions;
        r.tick=static_cast<unsigned>(world->stats().ticks);
        r.split=episode<data::train_episodes?data::Split::Train:data::Split::HeldOut;
        ai::typed_teaching_behavior(obs,action,choose_goal,r.label);
        if(conditional_focus()){
            if(r.label.focus!=model_focus)throw std::runtime_error("Conditional label target differs from model-selected actor");
            ++conditional_label_rows;conditional_focus_trace.push_back({{"episode",episode},{"decision",r.decision},{"model_focus",model_focus},{"label_focus",r.label.focus}});
        }
        data::validate(r,static_cast<unsigned>(records.size()-1),role,actual_seed);
        if(motion_audit){const auto *target=world->inspect(lane.target);if(!target)throw std::runtime_error("Missing motion-audit target");
            const auto &unit=world->catalog().units.at(target->base);Json route=nullptr;
            if(lane.target_route){const auto &plan=*lane.target_route;route={{"next_leg",plan.next_leg},{"first_start",plan.legs.front().start_tick},{"first_stop",plan.legs.front().stop_tick},{"first_speed",plan.legs.front().speed}};}
            target_motion_trace.push_back({{"episode",episode},{"decision",r.decision},{"tick",world->stats().ticks},{"base_speed",target->values.base(Value::MoveSpeed)},
                {"effective_speed",target->values.effective(Value::MoveSpeed)},{"velocity",target->values.velocity},{"ai",target->ai},{"moving",target->moving},
                {"route_points",target->route.size()},{"squad",target->squad},{"controller",static_cast<unsigned>(target->controller)},{"behavior",unit.behavior},
                {"autonomous",world->autonomous_policy(target->handle)},{"target_route",route},{"airborne",target->airborne},{"stepping",target->step_target.has_value()},
                {"think_at",target->think_at},{"path_at",target->path_at},{"path_failed",target->path_failed},{"awaiting_route",target->awaiting_route},
                {"manual_intent",target->manual_intent},{"goal_distance",target->tactical_order?world->terrain().space().dist(target->position,target->tactical_order->destination):0.},
                {"path_failure_count",world->path_failure_details().size()},{"has_vehicle",bool(target->vehicle)},{"attached",bool(target->attached_to)},
                {"has_tactical_order",target->tactical_order.has_value()},{"role",static_cast<unsigned>(target->role)}});}
        out={};out.typed_clocked=true;
        out.heads[0]={r.label.controls[0],r.label.controls[1]};
        out.heads[1]={r.label.controls[2],r.label.controls[3]};
        out.focus_logits.fill(-20);out.focus_logits[r.label.focus]=20;
        out.goal_logits.fill(-20);out.goal_logits[r.label.goal]=20;
        for(unsigned i=0;i<ai::typed_requests;++i) out.request_logits[i]=(r.label.semantic_requests&(1U<<i))?20.f:-20.f;
        // The expert label remains the desired feedback action. The collection
        // behavior occasionally displaces aim through the normal native command
        // path, creating corrective examples during Draw/Recovery as well as Idle.
        if(perturb_controls&&r.decision>=8&&(r.decision-8)%16<3) {
            const unsigned pulse=(r.decision-8)/16,quadrant=(pulse+episode)%4;
            const float magnitude=std::atanh(.6f);
            out.heads[0]={(quadrant&2)?magnitude:-magnitude,(quadrant&1)?magnitude:-magnitude};
            ++perturb_decisions;
        }
        if(behavior){auto body_input=batch.front();if(conditional_focus())body_input.observation=activation_lab_native::focus_canonical_observation(obs,model_focus);
            if(!behavior->submit_autonomous_weights_inference(behavior_weights,1,std::span(&body_input,1)))throw std::runtime_error("Corrective-data frozen behavior inference rejected");}
        pending=true;return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> batch) override {
        if(!pending || batch.size()!=1) return ai::Poll::Failed;
        if(behavior){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);auto result=behavior->read_autonomous_inference(batch);
            while(result==ai::Poll::Busy&&std::chrono::steady_clock::now()<deadline){std::this_thread::yield();result=behavior->read_autonomous_inference(batch);}
            if(result!=ai::Poll::Ready||!batch.front().typed_clocked)throw std::runtime_error("Corrective-data GPU inference failed or timed out");
            if(conditional_focus()){batch.front().focus_logits=selector_output.focus_logits;batch.front().goal_logits=selector_output.goal_logits;}
            if(conditional_focus())executed_output_trace.push_back({{"episode",episode},{"decision",records.back().decision},
                {"executed_output_fnv1a64_decimal",std::to_string(activation_lab_native::output_signature(batch.front()))}});
            expected_behavior_memory_=batch.front().memory;
            behavior_label_latent_squared_error+=std::norm(batch.front().heads[0]-out.heads[0]);++behavior_decisions;pending=false;return ai::Poll::Ready;}
        batch.front()=out;pending=false;return ai::Poll::Ready;
    }
private:
    ai::AutonomousOutput out{};
    ai::AutonomousMemory expected_behavior_memory_{};
    bool pending=false;
};
std::string hex(std::uint64_t h) {
    std::ostringstream s;s<<std::hex<<std::setw(16)<<std::setfill('0')<<h;return s.str();
}
void write_new(const fs::path &path,std::span<const std::byte> first,std::span<const std::byte> second={}) {
#ifdef _WIN32
    FILE *file=_wfopen(path.c_str(),L"wbx");
#else
    FILE *file=std::fopen(path.c_str(),"wbx");
#endif
    if(!file) throw std::runtime_error("Cannot exclusively create "+path.string());
    const bool ok=std::fwrite(first.data(),1,first.size(),file)==first.size() &&
                  (second.empty() || std::fwrite(second.data(),1,second.size(),file)==second.size());
    if(std::fclose(file)!=0 || !ok) throw std::runtime_error("Incomplete dataset write to "+path.string());
}
}
int main(int argc,char **argv) {
    try {
        if(argc<2) throw std::runtime_error("Usage: typed_activation_dataset ROOT [--output FILE] [--class ROLE]");
        const auto root=fs::canonical(argv[1]);
        fs::path file=root/"out/activation-lab-20261120/native-teacher.bin";
        unsigned role=1,seed_base=1468100U;bool balanced=false,normal_starts=false,custom_seeds=false,perturb_controls=false,motion_audit=false,siege_experiment=false,corrective_role_extension=false,same_bank_focus=false;fs::path behavior_file,selector_file;ai::TypedInputView input_view=ai::TypedInputView::Full;std::string scenario="foundation";
        for(int i=2;i<argc;i+=2) {
            if(i+1>=argc) throw std::runtime_error("Missing option argument");
            const std::string_view key=argv[i],value=argv[i+1];
            if(key=="--output") file=root/fs::path(value);
            else if(key=="--siege-experiment"){if(value!="true")throw std::runtime_error("Expected --siege-experiment true");siege_experiment=true;}
            else if(key=="--experimental-corrective-controls"){if(value!="true")throw std::runtime_error("Expected --experimental-corrective-controls true");corrective_role_extension=true;}
            else if(key=="--behavior-weights")behavior_file=root/fs::path(value);
            else if(key=="--behavior-selector-weights")selector_file=root/fs::path(value);
            else if(key=="--behavior-focus-canonical"){if(value!="true")throw std::runtime_error("Expected --behavior-focus-canonical true");same_bank_focus=true;}
            else if(key=="--input-view"){if(value!="full"&&value!="archer-minimal"&&value!="archer-contacts")throw std::runtime_error("Expected full, archer-minimal or archer-contacts");input_view=value=="full"?ai::TypedInputView::Full:value=="archer-minimal"?ai::TypedInputView::ArcherMinimal:ai::TypedInputView::ArcherContacts;}
            else if(key=="--balanced"){if(value!="true")throw std::runtime_error("Expected --balanced true");balanced=true;}
            else if(key=="--normal-starts"){if(value!="true")throw std::runtime_error("Expected --normal-starts true");normal_starts=true;}
            else if(key=="--perturb-controls"){if(value!="true")throw std::runtime_error("Expected --perturb-controls true");perturb_controls=true;}
            else if(key=="--motion-audit"){if(value!="true")throw std::runtime_error("Expected --motion-audit true");motion_audit=true;}
            else if(key=="--seed-base") {
                const auto parsed=std::from_chars(value.data(),value.data()+value.size(),seed_base);
                if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||seed_base>0x7fffffffU-512U)
                    throw std::runtime_error("Seed base must leave room for512 distinct31-bit candidates");
                custom_seeds=true;
            }
            else if(key=="--scenario") {scenario=value;(void)activation_lab_native::scenario_configuration(scenario);}
            else if(key=="--class") {
                auto parsed=std::from_chars(value.data(),value.data()+value.size(),role);
                if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || role>=7)
                    throw std::runtime_error("Expected role 0..6; siege additionally requires its explicit experimental flag");
            } else throw std::runtime_error("Unknown dataset option");
        }
        file=data::checked_path(root,file);
        const auto setup=activation_lab_native::scenario_configuration(scenario);
        if(balanced&&role!=1)throw std::runtime_error("Balanced steering collection currently qualifies Archer role1 only");
        if(!data::humanoid(role)&&!(siege_experiment&&role==4))throw std::runtime_error("Siege collection requires explicit opt-in");
        if(siege_experiment&&(role!=4||!normal_starts||scenario!="foundation"))throw std::runtime_error("Initial siege qualification requires role4, normal starts and foundation scenario");
        if(normal_starts&&balanced)throw std::runtime_error("Normal starts are separate from quadrant-balanced starts");
        if(corrective_role_extension&&(!perturb_controls||!normal_starts))throw std::runtime_error("Corrective role extension requires explicit pulses and normal starts");
        if(perturb_controls&&((role!=1&&!corrective_role_extension)||!behavior_file.empty()))throw std::runtime_error("Exploratory pulses require Archer or explicit corrective role extension, and no frozen behavior bank");
        if(!selector_file.empty()&&(behavior_file.empty()||role!=1||!normal_starts||input_view!=ai::TypedInputView::ArcherContacts))throw std::runtime_error("Conditional behavior collection requires a full Archer contact-view body, selector and normal starts");
        if(same_bank_focus&&(behavior_file.empty()||!selector_file.empty()||role!=1||!normal_starts||input_view!=ai::TypedInputView::ArcherContacts))throw std::runtime_error("Same-bank canonical collection requires one Archer contact-view behavior bank and normal starts");
        auto manifest=file;manifest.replace_extension(".json");
        if(fs::exists(file) || fs::exists(manifest)) throw std::runtime_error("Dataset or manifest already exists");
        fs::create_directories(file.parent_path());
        auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");author_combat_drill(catalog);
        auto compute=std::make_unique<Teacher>();auto *teacher=compute.get();teacher->role=role;teacher->perturb_controls=perturb_controls;teacher->motion_audit=motion_audit;teacher->experimental_siege=siege_experiment;
        Json behavior_receipt=nullptr;
        if(!behavior_file.empty()){
            behavior_file=fs::canonical(behavior_file);const auto relative=behavior_file.lexically_relative(root/"out/activation-lab-20261120");
            if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")throw std::runtime_error("Behavior weights must be laboratory-owned under the frozen root");
            std::ifstream prior_file(behavior_file.parent_path()/"results.json");Json prior;prior_file>>prior;const auto &source=prior.at("results").at(0);
            const bool full=prior["protocol"].value("graph_id",std::string{})=="typed-full-three-lstm-mixed-fixed-v1";
            if(!prior.value("completed",false)||(!full&&!prior["protocol"].value("direct_lstm_output",false))||prior["protocol"].value("lstm_only",false)||source["class"]!=role||source["configuration"]["mask"]!=31||prior["input_ablation"]["name"]!=ai::typed_input_view_name(input_view))
                throw std::runtime_error("Corrective collector requires complete full/direct mask31 class/view-matched receipt");
            if(full&&!normal_starts)throw std::runtime_error("Full-model rollouts require explicit normal starts with no demonstration override");
            const bool canonical=prior["training"].value("canonical_target_inputs",false);
            if(canonical&&selector_file.empty()&&!same_bank_focus)throw std::runtime_error("Canonical body rollouts require their separate learned selector or explicit verified same-bank routing");
            if(same_bank_focus&&!canonical)throw std::runtime_error("Same-bank canonical collection requires canonical-trained controls");
            if(!selector_file.empty()&&(!full||!canonical))throw std::runtime_error("Conditional rollouts require a canonical-trained full body");
            teacher->behavior_weights.resize(full?ai::TypedLayout::real_parameters:ai::TypedDirectReducedLayout::real_parameters);
            if(fs::file_size(behavior_file)!=teacher->behavior_weights.size()*sizeof(float))throw std::runtime_error("Behavior weight byte length mismatch");
            std::ifstream stream(behavior_file,std::ios::binary);stream.read(reinterpret_cast<char*>(teacher->behavior_weights.data()),teacher->behavior_weights.size()*sizeof(float));
            if(!stream||!(full?ai::valid_model_weights(teacher->behavior_weights,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)):ai::valid_reduced_typed_weights(teacher->behavior_weights,true)))throw std::runtime_error("Invalid corrective behavior bank");
            std::uint64_t h=14695981039346656037ULL;for(auto b:std::as_bytes(std::span(teacher->behavior_weights))){h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL;}
            if(source["final_hash"]!=hex(h))throw std::runtime_error("Behavior bank differs from its receipt hash");
            if(same_bank_focus&&!activation_lab_native::constant_focus_query(teacher->behavior_weights,full?ai::typed_graph:ai::direct_reduced_typed_graph))
                throw std::runtime_error("Same-bank canonical collection requires every incoming focus-query coefficient to be zero");
            teacher->same_bank_focus=same_bank_focus;
            Json selector_receipt=nullptr;
            if(!selector_file.empty()) {
                selector_file=fs::canonical(selector_file);const auto relative=selector_file.lexically_relative(root/"out/activation-lab-20261120");
                if(relative.empty()||relative.is_absolute()||*relative.begin()=="..")throw std::runtime_error("Selector weights must remain in the laboratory root");
                std::ifstream metadata(selector_file.parent_path()/"results.json");Json selected;metadata>>selected;const auto &bank=selected.at("results").at(0);
                if(!selected.value("completed",false)||selected["protocol"]["graph_id"]!=prior["protocol"]["graph_id"]||bank["class"]!=role||bank["configuration"]["mask"]!=31||selected["input_ablation"]["name"]!=ai::typed_input_view_name(input_view)||selected["training"].value("canonical_target_inputs",false)||fs::file_size(selector_file)!=ai::TypedLayout::real_parameters*sizeof(float))
                    throw std::runtime_error("Conditional selector class, topology, input view or lineage differs");
                teacher->selector_weights.resize(ai::TypedLayout::real_parameters);std::ifstream weights(selector_file,std::ios::binary);weights.read(reinterpret_cast<char*>(teacher->selector_weights.data()),teacher->selector_weights.size()*sizeof(float));
                if(!weights||!ai::valid_model_weights(teacher->selector_weights,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)))throw std::runtime_error("Invalid conditional selector coefficients");
                const auto digest=ai::hash_bytes(std::as_bytes(std::span(teacher->selector_weights)));if(bank["final_hash"]!=hex(digest))throw std::runtime_error("Conditional selector bank digest differs");
                selector_receipt={{"path",selector_file.string()},{"hash_fnv1a64",hex(digest)},{"own_recurrent_state",true},{"frozen",true}};
            }
            TypedLabOptions options;options.input_view=input_view;options.allow_secondary_raw_bank=!selector_file.empty();
            std::string error;teacher->behavior=full?make_typed_gpu(error,false,{},ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,options):make_reduced_typed_gpu(error,false,31,{},true,false,options);if(!teacher->behavior)throw std::runtime_error(error);
            behavior_receipt={{"path",behavior_file.string()},{"hash_fnv1a64",hex(h)},{"input_view",ai::typed_input_view_name(input_view)},
                {"graph_id",prior["protocol"]["graph_id"]},{"full_stack",full},{"native_demonstration_override",normal_starts?Json(false):Json(nullptr)},
                {"teacher_labels_only",true},{"teacher_actions_executed",false},{"training_updates",0},{"competency_qualification",false},
                {"selector",selector_receipt},{"same_bank_constant_focus_query",same_bank_focus},{"discarded_selector_peek_memory",same_bank_focus},
                {"canonical_controls",canonical},{"labels_conditioned_on_model_focus",teacher->conditional_focus()}};
        }
        teacher->records.reserve(data::episodes*data::decisions);
        ai::Learner bridge(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(compute),
                           {.weights=ai::WeightSet::AutonomousTypedClocked});
        bridge.mode(ai::Mode::Frozen);
        const auto original_digest=bridge.digest();
        Json rows=Json::array();
        std::array<std::uint32_t,data::episodes> selected_seeds{};unsigned attempts=0;
        for(unsigned e=0;e<data::episodes;) {
            const unsigned episode_attempt=attempts++;
            if(attempts>512)throw std::runtime_error("Could not collect all balanced steering quadrants");
            CombatDrillOptions options;options.classes={units[role]};options.copies=1;options.seed=data::seed(e);
            if(custom_seeds)options.seed=(e<data::train_episodes?0U:0x80000000U)|(seed_base+e);
            if(balanced)options.seed=(e<data::train_episodes?0U:0x80000000U)|(seed_base+episode_attempt);
            options.targets=setup.moving?DrillTargets::Moving:DrillTargets::Stationary;options.setup=DrillSetup::Level;
            options.distractions=setup.contacts?DrillDistractions::Contacts:DrillDistractions::Off;
            options.shaped=false;options.lesson_levels={setup.lesson_level};options.supervised_demonstration=!normal_starts;
            options.experimental_siege=siege_experiment;
            auto map=combat_drill_recipe(catalog.factions.size(),options);map.generate_scenery=false;
            Terrain terrain(map,options.seed,128,49);
            World world(catalog,terrain,false,48,std::span<const PropPlacement>{},false);
            world.reinforce_rate=0;world.ai=world.combat=true;world.set_relation(0,1,-1,true);
            ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
            world.attach_combat_ai(&bridge,modes);world.start_combat_drill(options);world.set_fast_forward(true);
            struct Damage {double applied=0;unsigned events=0;};auto damage=std::make_shared<Damage>();
            const auto &damage_lane=world.combat_drill()->lanes().front();
            world.observe_actor_damage([damage,source=damage_lane.trainee.ref,target=damage_lane.target](const ActorDamage &event){
                if(event.attacker==source&&event.victim==target){damage->applied+=event.applied;++damage->events;}});
            if(setup.freeze_target&&!world.add_modifier(world.combat_drill()->lanes().front().target,{"lab:stationary-target",Value::MoveSpeed,0,0}))throw std::runtime_error("Could not apply stationary-target collection modifier");
            teacher->world=&world;teacher->episode=e;teacher->actual_seed=options.seed;teacher->goal_age=ai::autonomous_goal_period;teacher->goal_id=0;teacher->begin_behavior_episode();
            bool accepted=true;
            if(balanced){while(teacher->records.size()==e*data::decisions&&world.stats().ticks<12)world.step();
                if(teacher->records.size()==e*data::decisions)throw std::runtime_error("No initial balanced teacher observation");const auto &first=teacher->records.back();
                const float yaw=std::tanh(first.label.controls[0])*first.observation.self[ai::AutoLookRateLimit],
                            pitch=std::tanh(first.label.controls[1])*first.observation.self[ai::AutoLookRateLimit];
                const unsigned quadrant=(yaw>0?2U:0U)+(pitch>0?1U:0U);
                accepted=first.label.focus<ai::autonomous_actor_rows&&quadrant==e%4&&std::abs(yaw)>=.5f&&std::abs(pitch)>=.5f;
                if(!accepted){world.attach_combat_ai(nullptr);bridge.end_world();teacher->world=nullptr;teacher->records.resize(e*data::decisions);continue;}}
            while(world.stats().ticks<240) world.step();
            const auto &lane=world.combat_drill()->lanes().front();const auto score=lane.totals();
            if(teacher->records.size()!=(e+1)*data::decisions || bridge.training_updates() || bridge.stats().rejected_updates || bridge.stats().missed || bridge.stats().cpu_inferences)
                throw std::runtime_error("Incomplete or unhealthy native teacher episode");
            rows.push_back({{"episode",e},{"seed",options.seed},{"role",role},{"unit",units[role]},
                            {"split",e<data::train_episodes?"train":"held-out"},{"phase",teacher->behavior?"frozen-model trajectory with teacher labels":normal_starts?"teacher-controlled normal starts":"Demo"},
                            {"skill",drill_skill_name(lane.skill)},
                            {"records",data::decisions},{"ticks",world.stats().ticks},{"hits",score.hits},
                            {"heals",score.heals},{"effective_healing",score.effective_healing},
                            {"primary_target_applied_damage",damage->applied},{"primary_target_damage_events",damage->events},
                            {"primary_choices",score.primary_choices},{"release_choices",score.release_choices},
                            {"attempts",score.attempts},{"projectile_hits",score.projectile_hits},
                            {"resolved_projectiles",score.resolved_projectiles}});
            world.attach_combat_ai(nullptr);bridge.end_world();teacher->world=nullptr;
            selected_seeds[e]=options.seed;++e;
        }
        if(original_digest!=bridge.digest()) throw std::runtime_error("Teacher command bridge changed weights");
        data::Header header;header.role=role;header.records_fnv1a=data::digest(teacher->records);
        if(balanced||custom_seeds){data::SeededHeader seeded;header.version=2;header.header_bytes=sizeof(seeded);seeded.header=header;seeded.seeds=selected_seeds;
            write_new(file,std::as_bytes(std::span(&seeded,1)),std::as_bytes(std::span(teacher->records)));}
        else write_new(file,std::as_bytes(std::span(&header,1)),std::as_bytes(std::span(teacher->records)));
        const auto verified=data::read(root,file,siege_experiment);
        std::array<unsigned,ai::typed_requests> eligible{},positives{};
        std::array<unsigned,4> positive_controls{},negative_controls{};
        for(const auto &record:verified){const auto mask=ai::typed_request_mask(record.observation);
            for(unsigned k=0;k<ai::typed_requests;++k)if(mask&(1U<<k)){++eligible[k];positives[k]+=(record.label.semantic_requests&(1U<<k))!=0;}
            for(unsigned k=0;k<4;++k){positive_controls[k]+=record.label.controls[k]>.01f;negative_controls[k]+=record.label.controls[k]<-.01f;}}
        Json receipt={{"file",file.filename().string()},{"format_version",header.version},{"typed_schema",header.schema},
                      {"records",verified.size()},{"record_bytes",sizeof(data::Record)},{"records_fnv1a64",hex(header.records_fnv1a)},
                      {"phase","Demo"},{"controller","native teacher through Frozen command/observation bridge"},
                      {"weight_owner","collector bridge only; separate reduced lab trains on observations and teacher labels"},
                      {"bridge_weight_digest_before_and_after",hex(original_digest)},{"accepted_training_updates",bridge.training_updates()},
                      {"rejected_training_updates",bridge.stats().rejected_updates},{"scoring","teacher-controlled native drill outcomes"},{"episode_rows",rows}};
        receipt["label_coverage"]={{"eligible_by_request",eligible},{"positive_by_request",positives},
            {"controls_positive_above_01",positive_controls},{"controls_negative_below_minus_01",negative_controls},
            {"controls_order",{"yaw","pitch","forward","right"}}};
        for(unsigned split=0;split<2;++split){std::array<unsigned,ai::typed_requests> offered{},positive{};std::array<unsigned,65> focus{};
            for(const auto &record:verified)if((record.split==data::Split::HeldOut)==bool(split)){
                const auto mask=ai::typed_request_mask(record.observation);++focus[record.label.focus];
                for(unsigned request=0;request<ai::typed_requests;++request)if(mask&(1U<<request)){++offered[request];positive[request]+=(record.label.semantic_requests&(1U<<request))!=0;}}
            receipt["label_coverage_by_split"][split?"held_out":"training"]={{"eligible_by_request",offered},{"positive_by_request",positive},{"focus_by_original_slot",focus}};
        }
        receipt["scenario"]=scenario;receipt["stationary_target_intervention"]=setup.freeze_target;
        receipt["normal_initial_poses"]=normal_starts;
        receipt["experimental_siege"]=siege_experiment;
        receipt["experimental_corrective_role_extension"]=corrective_role_extension;
        receipt["custom_seed_base"]=custom_seeds?Json(seed_base):Json(nullptr);
        receipt["actual_episode_seeds"]=selected_seeds;
        if(motion_audit)receipt["target_motion_audit"]=teacher->target_motion_trace;
        receipt["exploratory_look_pulses"]={{"enabled",perturb_controls},{"actual_inference_decisions",teacher->perturb_decisions},
            {"first_decision",8},{"period_decisions",16},{"duration_decisions",3},{"component_fraction_of_native_rate",.6},
            {"quadrant", "(pulse + episode) modulo4"},{"teacher_labels_unchanged",true},{"direct_actor_state_edits",false}};
        if(perturb_controls){receipt["controller"]="native teacher with deterministic exploratory look pulses; expert labels only";
            receipt["phase"]="perturbed training trajectories, not skill qualification";receipt["scoring"]="exploratory teacher-controlled collection; not autonomous qualification";}
        if(normal_starts&&!teacher->behavior)receipt["phase"]="teacher-controlled normal-start collection; no qualification claim";
        if(teacher->behavior){receipt["behavior"]=behavior_receipt;receipt["behavior"]["gpu_inferences_including_rejected_candidates"]=teacher->behavior_decisions;
            receipt["behavior"]["selector_gpu_inferences"]=teacher->selector_decisions;receipt["behavior"]["conditional_label_rows"]=teacher->conditional_label_rows;
            if(teacher->conditional_focus())receipt["behavior"]["conditional_focus_trace"]=teacher->conditional_focus_trace;
            if(teacher->conditional_focus())receipt["behavior"]["executed_output_trace"]=teacher->executed_output_trace;
            receipt["behavior"]["memory_continuity_max_error"]=teacher->behavior_memory_continuity_max_error;
            receipt["behavior"]["model_teacher_look_latent_rmse_including_candidates"]=std::sqrt(teacher->behavior_label_latent_squared_error/(2*teacher->behavior_decisions));
            receipt["controller"]="frozen GPU model; expert queried for labels only";receipt["scoring"]="model-controlled corrective-data collection, not independent qualification";receipt["phase"]="model trajectory / teacher labels";}
        receipt["balanced_initial_corrections"]=balanced;
        if(balanced)receipt["balanced_collection"]={{"quadrant_order",{"left-down","left-up","right-down","right-up"}},
            {"minimum_initial_control_rad_s",.5},{"actual_episode_seeds",selected_seeds},{"candidate_starts_examined",attempts},
            {"selection","initial teacher yaw/pitch signs and magnitudes only; native held-out evaluation remains separate"}};
        receipt["scenario_coverage"]={{"lesson_level",setup.lesson_level},{"moving_targets",setup.moving},{"class_ability_scenarios",false},
            {"injured_ally_for_capable_healers",setup.contacts},
            {"enemy_fire",false},{"navigation",false},{"note","An unoffered action or zero denominator does not establish inability"}};
        const auto json=receipt.dump(2)+"\n";
        write_new(manifest,std::as_bytes(std::span(json.data(),json.size())));
        std::cout<<verified.size()<<" verified teacher decisions, "<<file<<'\n';return 0;
    } catch(const std::exception &err) {std::cerr<<err.what()<<'\n';return 1;}
}
