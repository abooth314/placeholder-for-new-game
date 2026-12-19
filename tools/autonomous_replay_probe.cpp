#include "app/training_episode.hpp"
#include "app/combat_gpu.hpp"
#include "app/typed_gpu.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include "sim/world.hpp"
#include "steering_probe.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

// Bounded native replay-mix experiment. The supplied bank is read-only; all
// experimental weights stay in memory and no player profile is opened.
int main(int argc,char **argv) {
    using namespace curved;namespace ai=combat_ai;namespace fs=std::filesystem;using Json=nlohmann::json;
    try {
        if(argc<6) throw std::runtime_error("Pass ROOT CHECKPOINT RECEIPT PERIOD UPDATES_PER_CLASS [GUIDED_CURRICULUM] [--rolling] [--clock-mode learned|every-decision] [--gradient-filter slow|fast|none] [--filter-gain 0..4] [--supervised-sampler events|steering] [--eval-count 1..64] [--eval-seed N] [--fresh-eval-seed N] [--steering-eval] [--inspect-model N]");
        bool rolling=false,steering_evaluation=false;fs::path curriculum;std::string filter_name="slow",sampler_name="events";
        TypedGradientFilter filter;unsigned evaluation_count=16,evaluation_seed=48201;
        ai::TypedClockMode clock_mode=ai::TypedClockMode::Learned;std::string clock_name="learned";
        unsigned fresh_seed=0,inspected_model=1,steering_followup=16;
        for(int i=6;i<argc;++i) {
            const std::string_view arg=argv[i];
            if(arg=="--rolling") rolling=true;
            else if(arg=="--steering-eval") steering_evaluation=true;
            else if(arg=="--clock-mode" && i+1<argc) clock_name=argv[++i];
            else if(arg=="--gradient-filter" && i+1<argc) filter_name=argv[++i];
            else if(arg=="--filter-gain" && i+1<argc) filter.gain=std::stof(argv[++i]);
            else if(arg=="--supervised-sampler" && i+1<argc) sampler_name=argv[++i];
            else if(arg=="--eval-count" && i+1<argc) evaluation_count=std::stoul(argv[++i]);
            else if(arg=="--eval-seed" && i+1<argc) evaluation_seed=std::stoul(argv[++i]);
            else if(arg=="--fresh-eval-seed" && i+1<argc) fresh_seed=std::stoul(argv[++i]);
            else if(arg=="--inspect-model" && i+1<argc) inspected_model=std::stoul(argv[++i]);
            else if(arg=="--steering-followup" && i+1<argc) steering_followup=std::stoul(argv[++i]);
            else if(!arg.starts_with("--") && curriculum.empty()) curriculum=argv[i];
            else throw std::runtime_error("Unknown or incomplete probe option");
        }
        if(filter_name!="slow" && filter_name!="fast" && filter_name!="none") throw std::runtime_error("Unknown gradient filter");
        if(clock_name!="learned" && clock_name!="every-decision") throw std::runtime_error("Unknown clock mode");
        if(clock_name=="every-decision") clock_mode=ai::TypedClockMode::EveryDecision;
        if(sampler_name!="events" && sampler_name!="steering" && sampler_name!="paired") throw std::runtime_error("Unknown supervised sampler");
        if(filter_name=="fast") filter.component=TypedGradientComponent::FastResidual;
        if(evaluation_count<1 || evaluation_count>64 || evaluation_seed==0 || evaluation_seed>0x7fffffffU-evaluation_count)
            throw std::runtime_error("Bounded held-out seed/count required");
        if(inspected_model>=ai::classes || fresh_seed>0x7fffffffU-evaluation_count)
            throw std::runtime_error("Invalid steering evaluation model/seed");
        if(steering_followup<3 || steering_followup>16) throw std::runtime_error("Steering follow-up must be3..16decisions");
        const auto root=fs::weakly_canonical(argv[1]),checkpoint=fs::weakly_canonical(argv[2]);
        const auto output=fs::absolute(argv[3]);
        if(fs::weakly_canonical(output)==checkpoint || (fs::exists(output) && fs::equivalent(output,checkpoint)))
            throw std::runtime_error("Receipt must not overwrite the supplied checkpoint");
        const auto relative=fs::weakly_canonical(output).lexically_relative(root/"out");
        if(relative.empty() || relative.is_absolute() || std::ranges::any_of(relative,[](const auto &p){return p=="..";}))
            throw std::runtime_error("Receipt must stay under repository out");
        const unsigned period=std::stoul(argv[4]),budget=std::stoul(argv[5]);
        if(period<1 || period>10 || budget<1 || budget>256) throw std::runtime_error("Bounded period1..10 and updates1..256 required");
        std::array<unsigned,ai::classes> levels{},periods{};periods.fill(period);
        if(!curriculum.empty()) {
            const auto context=fs::weakly_canonical(curriculum);
            const auto context_relative=context.lexically_relative(root/"out");
            if(context_relative.empty() || context_relative.is_absolute() ||
                std::ranges::any_of(context_relative,[](const auto &p){return p=="..";}))
                throw std::runtime_error("Guided curriculum input must stay under repository out");
            std::ifstream stream(context);const auto saved=Json::parse(stream);
            if(saved.value("family","")!="autonomous-typed-clocked-v1" || !saved.value("guided",false))
                throw std::runtime_error("Expected typed guided curriculum");
            const auto &combat=saved.at("pacing").at("combat");
            for(unsigned model=0;model<ai::classes;++model) {
                if(const auto row=combat.find(std::to_string(model));row!=combat.end())
                    levels[model]=row->at("level").get<unsigned>();
                if(levels[model]>4) throw std::runtime_error("Unknown combat lesson level");
                periods[model]=levels[model]==0?1:levels[model]>=2?10:4;
            }
        }
        std::string error;auto compute=make_typed_gpu(error,true,filter,clock_mode);
        if(!compute) throw std::runtime_error(error);
        steering_probe::ObserverCompute *observer=nullptr;
        if(steering_evaluation) {
            auto watched=std::make_unique<steering_probe::ObserverCompute>(std::move(compute));observer=watched.get();observer->clock_mode=clock_mode;compute=std::move(watched);
        }
        ai::LearnerOptions options{.weights=ai::WeightSet::AutonomousTypedClocked};options.seed_checkpoint=checkpoint;
        if(rolling) options.accepted_updates_per_class_limit=budget;
        options.steering_followup_decisions=steering_followup;
        if(sampler_name=="steering") options.supervised_sampling=ai::SupervisedReplaySampling::SteeringCoverage;
        if(sampler_name=="paired") options.supervised_sampling=ai::SupervisedReplaySampling::PairedTrajectories;
        if(filter_name=="none") options.trial=ai::TrainingTrial::Baseline;
        ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(compute),options);
        if(learner.checkpoint_status().find("loaded")==std::string_view::npos)
            throw std::runtime_error("Probe requires a validated learned checkpoint");
        Json report{{"checkpoint",checkpoint.string()},{"period",period},{"class_levels",levels},{"replay_periods",periods},
                    {"supervised_sampler",sampler_name},
                    {"clock_mode",clock_name},
                    {"steering_followup_decisions",steering_followup},
                    {"accepted_update_limit_per_class",rolling?budget:0},
                    {"gradient_filter",{{"component",filter_name},{"decay",filter.decay},{"gain",filter_name=="none"?0.f:filter.gain},
                                        {"formula",filter_name=="none"?"g":filter_name=="fast"?"g + gain*(g - EMA(g))":"g + gain*EMA(g)"}}},
                    {"evaluation_count",evaluation_count},{"evaluation_seed",evaluation_seed},
                    {"fresh_evaluation_seed",fresh_seed},{"steering_evaluation",steering_evaluation},{"inspected_model",inspected_model},
                    {"collection_protocol",rolling?"fresh_rolling_native":"fixed_collection_then_replay"},
                    {"additional_updates_per_class",budget},
                    {"start_updates",learner.training_updates()},{"start_digest",learner.digest()}};
        const auto save=[&] {fs::create_directories(output.parent_path());std::ofstream(output)<<report.dump(2)<<'\n';};
        std::array<std::uint64_t,ai::classes> observed_batch{};
        const auto capture_batches=[&] {
            for(unsigned model=0;model<ai::classes;++model) {
                const auto &batch=learner.stats().autonomous_completed_batches[model];
                if(!batch.completed || batch.sequence==observed_batch[model]) continue;
                observed_batch[model]=batch.sequence;if(!batch.accepted) continue;
                auto &all=report["accepted_batch_observations"][std::to_string(model)];
                all=all.is_null()?1U:all.get<unsigned>()+1;
                auto &budget=report["learning_budget"][std::to_string(model)];
                if(budget.is_null()) budget=Json::object();
                budget["learning_steps"]=budget.value("learning_steps",0U)+batch.learning_steps;
                budget["burn_in_steps"]=budget.value("burn_in_steps",0U)+batch.burn_in_steps;
                budget["paired_batches"]=budget.value("paired_batches",0U)+(batch.sequence_count==2);
                budget["pair_attempts"]=budget.value("pair_attempts",0U)+batch.paired_attempts;
                budget["pair_fallbacks"]=budget.value("pair_fallbacks",0U)+batch.paired_fallbacks;
                if(batch.sequence_count==2) {
                    if(batch.learning_steps!=32 || batch.sequence_learning_steps!=std::array<unsigned,2>{16,16} ||
                       !batch.sequence_chain_ids[0] || batch.sequence_chain_ids[0]==batch.sequence_chain_ids[1])
                        throw std::runtime_error("Invalid paired replay receipt");
                    report["paired_receipts"].push_back({{"model",model},{"source",batch.supervised_source},
                        {"axis",batch.paired_axis},{"chain_ids",batch.sequence_chain_ids},
                        {"learning_steps",batch.sequence_learning_steps},{"mean_look_targets",batch.sequence_mean_look_targets}});
                }
                if(!batch.supervised_source) continue;
                auto &exposure=report["supervised_exposure"][std::to_string(model)][std::to_string(batch.supervised_source)];
                if(exposure.is_null()) exposure=Json::object();
                const auto add=[&](const char *key,unsigned amount) { exposure[key]=exposure.value(key,0U)+amount; };
                add("batches",1);add("learning_steps",batch.learning_steps);add("first_second_steps",batch.early_supervised_steps);
                add("legacy_selections",batch.steering_bucket==0);add("directional_selections",batch.steering_bucket!=0);
                add("event_labels",batch.label_events);
                for(unsigned bucket=0;bucket<4;++bucket) {
                    auto &count=exposure["direction_labels"][std::to_string(bucket+1)];
                    count=count.is_null()?batch.steering_labels[bucket]:count.get<unsigned>()+batch.steering_labels[bucket];
                }
                add("draw_labels",batch.trigger_labels[ai::AutoPrimary]);add("release_labels",batch.trigger_labels[ai::AutoRelease]);
            }
        };
        const auto evaluate=[&](const char *label) {
            const auto digest=learner.digest(),updates=learner.training_updates();Json results=Json::array();
            const auto prior=learner.stats().autonomous_controls[1];
            std::vector<float> response_weights;
            const unsigned total=evaluation_count*(fresh_seed?2:1);
            for(unsigned i=0;i<total;++i) {
                const unsigned seed=(i<evaluation_count?evaluation_seed:fresh_seed)+i%evaluation_count;
                TrainingEpisodeSpec spec{TrainingLesson::SkillCombat,seed|0x80000000U,0,0,i};
                spec.phase=TrainingPhase::Evaluation;spec.demonstrations=false;spec.class_levels=levels;
                auto episode=make_training_episode(root/"assets",spec,learner);episode->world().set_fast_forward(true);
                bool captured=false;
                steering_probe::Trial steering;
                if(observer) {
                    observer->world=&episode->world();observer->learner=&learner;observer->trial=&steering;observer->weights=&response_weights;
                    observer->model=inspected_model;observer->responses=i%evaluation_count<12;
                }
                while(!episode->finished()) {
                    if(rolling && i==0 && !captured) for(auto actor:episode->world().actors()) {
                        const auto *body=episode->world().inspect(actor);unsigned model=ai::classes;
                        if(body && body->faction==0 && learner.profile(body->base,model) && model==1) {learner.inspect_actor(actor.ref);break;}
                    }
                    episode->step();
                    if(rolling && i==0 && !captured && episode->world().time()>=1.) {
                        const auto *view=learner.inspection();
                        if(!view || !view->autonomous) continue;
                        const auto &snapshot=*view->autonomous;
                        std::vector<float> weights(ai::TypedLayout::real_parameters);bool found=false;
                        for(unsigned bank=0;bank<ai::inference_banks && !found;++bank)
                            found=learner.compute()->read_autonomous_weights(bank*ai::classes+1,weights);
                        if(!found) throw std::runtime_error("No resident gate-sample bank");
                        ai::AutonomousInput input;input.model=1;input.observation=snapshot.observation;input.memory=snapshot.initial_memory;
                        std::vector<std::complex<float>> nodes(ai::typed_graph.nodes);
                        const auto reference=ai::typed_reference(weights,input,nodes,clock_mode);float error=0;
                        for(unsigned j=0;j<ai::typed_state_floats;++j) {
                            if(!std::isfinite(reference.memory[j]) || !std::isfinite(snapshot.output.memory[j]))
                                throw std::runtime_error("Nonfinite gate-sample reference/native state");
                            error=std::max(error,std::abs(reference.memory[j]-snapshot.output.memory[j]));
                        }
                        if(error>.01f) throw std::runtime_error("Gate sample does not match native recurrent state");
                        Json stages=Json::array();
                        for(const auto &s:ai::typed_graph.stages) {
                            std::array<double,3> means{},saturated{};double radius=0;
                            for(unsigned neuron=0;neuron<ai::typed_width;++neuron) {
                                for(unsigned gate=0;gate<3;++gate) {
                                    const float value=ai::typed_sigmoid(nodes[s.gates+gate*ai::typed_width+neuron].real());
                                    means[gate]+=value/ai::typed_width;saturated[gate]+=double(value<.01f || value>.99f)/ai::typed_width;
                                }
                                radius+=std::abs(nodes[s.gates+3*ai::typed_width+neuron])/ai::typed_width;
                            }
                            stages.push_back({{"input_forget_output_mean",means},{"saturated_fraction",saturated},{"mean_candidate_radius",radius}});
                        }
                        report[std::string(label)+"_gate_sample"]={{"model",1},{"seconds",episode->world().time()},
                            {"native_reference_memory_error",error},{"stages",stages}};
                        captured=true;learner.inspect_actor(0);
                    }
                }
                if(!learner.settle()) throw std::runtime_error("Evaluation did not settle");
                if(observer) {observer->trial=nullptr;observer->world=nullptr;observer->weights=nullptr;}
                auto metrics=episode->metrics();metrics["evaluation_bank"]=i<evaluation_count?"matched":"fresh";
                if(steering_evaluation) {
                    if(steering.observations<75) throw std::runtime_error("Insufficient native steering observations");
                    metrics["steering"]=steering.metrics(inspected_model);
                }
                results.push_back(std::move(metrics));learner.inspect_actor(0);learner.end_world();
                if(i%4==3) std::cerr<<"Frozen seeds "<<i+1<<'/'<<total<<"\n";
            }
            if(learner.digest()!=digest || learner.training_updates()!=updates) throw std::runtime_error("Frozen probe changed weights");
            Json controls=Json::array();
            for(unsigned model=0;model<ai::classes;++model) {
                const auto &now=learner.stats().autonomous_controls[1][model];const auto &old=prior[model];
                const auto count=now.decisions-old.decisions;if(!count) continue;
                const auto mean=[](const auto &a,const auto &b) {return (a.sum-b.sum)/std::max(std::uint64_t{1},a.count-b.count);};
                controls.push_back({{"model",model},{"decisions",count},
                    {"pitch_limit_fraction",double(now.pitch_limit_decisions-old.pitch_limit_decisions)/count},
                    {"visible_hostile_fraction",double(now.visible_hostile_decisions-old.visible_hostile_decisions)/count},
                    {"mean_look_command",{mean(now.command[0],old.command[0]),mean(now.command[1],old.command[1])}},
                    {"primary_requests",now.semantic_pressed[ai::AutoPrimary]-old.semantic_pressed[ai::AutoPrimary]},
                    {"release_requests",now.semantic_pressed[ai::AutoRelease]-old.semantic_pressed[ai::AutoRelease]}});
            }
            report[std::string(label)+"_controls"]=std::move(controls);
            return results;
        };
        report["before"]=evaluate("before");save();std::cerr<<"Matched baseline complete\n";
        report["collection"]=Json::array();
        const auto start=learner.stats().updates,start_supervised=learner.stats().demonstration_updates;
        const auto finished=[&] {
            bool any=false;
            for(unsigned model=0;model<ai::classes;++model) if(learner.stats().demonstration_decisions[model]>0) {
                any=true;if(learner.stats().updates[model]-start[model]<budget) return false;
            }
            return any;
        };
        std::unique_ptr<TrainingEpisode> episode;
        for(unsigned i=0;i<(rolling?512U:8U) && (!rolling || !finished());++i) {
            TrainingEpisodeSpec spec{TrainingLesson::SkillCombat,921137U+i,0,0,i};
            spec.phase=rolling?(i%6==0?TrainingPhase::Demonstration:i%6==4?TrainingPhase::Validation:TrainingPhase::Practice):
                i%2?TrainingPhase::Practice:TrainingPhase::Demonstration;
            spec.demonstrations=spec.phase!=TrainingPhase::Validation;spec.class_levels=levels;
            if(!episode || !episode->reset(spec)) episode=make_training_episode(root/"assets",spec,learner);
            episode->world().set_fast_forward(true);
            for(unsigned model=0;model<ai::classes;++model) learner.demonstration_replay_period(model,periods[model]);
            while(!episode->finished()) {episode->step();capture_batches();}
            if(!learner.settle()) throw std::runtime_error("Collection did not settle");
            capture_batches();
            report["collection"].push_back(episode->metrics());learner.end_world();
            if(i%12==11) {
                report["fresh_exercises"]=i+1;save();
                std::cerr<<"Fresh exercises "<<i+1<<"; accepted updates "<<learner.training_updates()-report["start_updates"].get<std::uint64_t>()<<'\n';
            }
        }
        episode.reset();
        const auto gradient_scales=[&] {
            std::vector<float> gradient(ai::TypedLayout::real_parameters);Json layers=Json::array();
            if(learner.compute()->read_autonomous_average(1,gradient)) for(const auto &m:ai::typed_graph.matrices) {
                const unsigned first=2*m.weights,count=2*m.rows*(m.columns+1);double squared=0;float peak=0;unsigned small=0;
                for(unsigned i=first;i<first+count;++i) {
                    const auto v=gradient[i];squared+=double(v)*v;peak=std::max(peak,std::abs(v));small+=std::abs(v)<1.e-8f;
                }
                layers.push_back({{"rms",std::sqrt(squared/count)},{"max",peak},{"below_1e8_fraction",double(small)/count}});
            }
            return layers;
        };
        report["collection_gradient_scales"]=gradient_scales();save();learner.mode(ai::Mode::Learn);
        for(unsigned model=0;model<ai::classes;++model) learner.demonstration_replay_period(model,periods[model]);
        const auto initial=learner.stats().updates,initial_supervised=learner.stats().demonstration_updates;
        const auto replay_finished=[&] {
            for(unsigned model=0;model<ai::classes;++model)
                if(learner.stats().demonstration_decisions[model]>0 && learner.stats().updates[model]-initial[model]<budget) return false;
            return true;
        };
        for(unsigned i=0;!rolling && i<7*(budget+8) && !replay_finished();++i) {
            learner.tick(100000U+30U*i,{});
            if(!learner.settle()) throw std::runtime_error("Replay update did not settle");
            capture_batches();
            if(i%64==0) std::cerr<<"Replay updates "<<learner.training_updates()-report["start_updates"].get<std::uint64_t>()<<'\n';
        }
        if(rolling?!finished():!replay_finished()) throw std::runtime_error("Bounded training budget did not complete");
        for(unsigned model=0;model<ai::classes;++model)
            if(periods[model]==1 && learner.stats().updates[model]-(rolling?start[model]:initial[model])!=
                learner.stats().demonstration_updates[model]-(rolling?start_supervised[model]:initial_supervised[model]))
                throw std::runtime_error("Imitation-only replay mixed in policy updates");
        report["updates"]=learner.stats().updates;report["supervised_updates"]=learner.stats().demonstration_updates;
        report["fresh_exercises"]=report["collection"].size();
        report["rejected"]=learner.stats().rejected_updates;report["final_gradient_scales"]=gradient_scales();save();report["after"]=evaluate("after");
        report["final_updates"]=learner.training_updates();report["final_digest"]=learner.digest();report["completed"]=true;
        save();std::cerr<<"Native replay probe complete\n";return 0;
    } catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
