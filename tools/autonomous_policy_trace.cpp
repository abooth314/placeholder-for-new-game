#include "app/training_episode.hpp"
#include "app/combat_gpu.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include "sim/autonomous_demonstration.hpp"
#include "sim/world.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

// Read-only native control trace. The teacher is an observer reference and
// never supplies a command, reward, target, or label to the Frozen actor.
int main(int argc,char **argv) {
    using namespace curved;namespace ai=combat_ai;namespace fs=std::filesystem;using Json=nlohmann::json;
    try {
        if(argc!=5 && (argc!=6 || std::string_view(argv[5])!="--nodes"))
            throw std::runtime_error("Pass ROOT CHECKPOINT RECEIPT CLASS [--nodes]");
        const auto root=fs::weakly_canonical(argv[1]),checkpoint=fs::weakly_canonical(argv[2]),output=fs::absolute(argv[3]);
        if(fs::weakly_canonical(output)==checkpoint || (fs::exists(output) && fs::equivalent(output,checkpoint)))
            throw std::runtime_error("Receipt must not overwrite the supplied checkpoint");
        const auto relative=fs::weakly_canonical(output).lexically_relative(root/"out");
        if(relative.empty() || relative.is_absolute() || std::ranges::any_of(relative,[](const auto &p){return p=="..";}))
            throw std::runtime_error("Receipt must stay under repository out");
        std::string error;auto compute=make_combat_gpu(error,false,ai::NetworkSize::AutonomousTypedClocked,false);
        if(!compute) throw std::runtime_error(error);
        ai::LearnerOptions options{.weights=ai::WeightSet::AutonomousTypedClocked};options.seed_checkpoint=checkpoint;
        ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(compute),options);
        const auto digest=learner.digest(),updates=learner.training_updates();
        TrainingEpisodeSpec spec{TrainingLesson::SkillCombat,48201U|0x80000000U,0,0,0};
        spec.phase=TrainingPhase::Evaluation;spec.demonstrations=false;
        auto episode=make_training_episode(root/"assets",spec,learner);auto &world=episode->world();world.set_fast_forward(true);
        Json trace=Json::array(),nodes=Json::array();std::uint64_t previous=~std::uint64_t{};
        unsigned decisions=0;
        std::vector<float> weights;std::vector<std::complex<float>> captured;
        if(argc==6) {weights.resize(ai::TypedLayout::real_parameters);captured.resize(ai::typed_graph.nodes);}
        while(world.time()<32) {
            Handle actor{};
            for(auto handle:world.actors()) if(const auto *body=world.inspect(handle);body && body->faction==0 && body->base==argv[4]) {actor=handle;break;}
            if(!actor) throw std::runtime_error("Requested class is absent from native lesson");
            learner.inspect_actor(actor.ref);world.step();
            const auto *view=learner.inspection();const auto *body=world.inspect(actor);
            if(!view || !view->autonomous || !body || view->tick==previous) continue;
            previous=view->tick;const auto &a=*view->autonomous;const auto &kit=world.catalog().units.at(body->base);
            if(argc==6 && decisions%10==0 && nodes.size()<16) {
                unsigned model=0;if(!learner.profile(body->base,model)) throw std::runtime_error("Unknown trace class");
                bool found=false;
                for(unsigned bank=0;bank<ai::inference_banks && !found;++bank)
                    found=learner.compute()->read_autonomous_weights(bank*ai::classes+model,weights);
                if(!found) throw std::runtime_error("No resident Frozen bank for node trace");
                ai::AutonomousInput input;input.model=model;input.observation=a.observation;input.memory=a.initial_memory;
                const auto reference=ai::typed_reference(weights,input,captured);float error=0;
                const auto compare=[&](float x,float y) {
                    if(!std::isfinite(x) || !std::isfinite(y)) throw std::runtime_error("Nonfinite diagnostic reference/native output");
                    error=std::max(error,std::abs(x-y));
                };
                for(unsigned i=0;i<2;++i) {compare(reference.heads[i].real(),a.output.heads[i].real());compare(reference.heads[i].imag(),a.output.heads[i].imag());}
                for(unsigned i=0;i<ai::typed_requests;++i) compare(reference.request_logits[i],a.output.request_logits[i]);
                for(unsigned i=0;i<ai::typed_state_floats;++i) compare(reference.memory[i],a.output.memory[i]);
                if(error>.01f) throw std::runtime_error("Node trace does not match native controls and recurrent memory");
                Json stages=Json::array(),dense=Json::array();
                for(unsigned stage=0;stage<3;++stage) {
                    const auto &s=ai::typed_graph.stages[stage];Json gates=Json::array();
                    for(unsigned group=0;group<3;++group) {
                        double sum=0;float low=1,high=0;unsigned saturated=0;
                        for(unsigned i=0;i<ai::typed_width;++i) {
                            const float gate=ai::typed_sigmoid(captured[s.gates+group*ai::typed_width+i].real());
                            sum+=gate;low=std::min(low,gate);high=std::max(high,gate);saturated+=gate<.01f || gate>.99f;
                        }
                        gates.push_back({{"mean",sum/ai::typed_width},{"min",low},{"max",high},{"saturated_fraction",double(saturated)/ai::typed_width}});
                    }
                    double cell=0,candidate=0;float peak=0;
                    for(unsigned i=0;i<ai::typed_width;++i) {
                        const float value=std::abs(captured[s.cell+i]);cell+=value;peak=std::max(peak,value);
                        candidate+=std::abs(captured[s.gates+3*ai::typed_width+i]);
                    }
                    stages.push_back({{"input_forget_output_gates",gates},{"mean_cell_magnitude",cell/ai::typed_width},
                        {"max_cell_magnitude",peak},{"mean_candidate_preactivation_magnitude",candidate/ai::typed_width}});
                }
                for(unsigned matrix:{0U,2U,4U,6U}) {
                    const auto &m=ai::typed_graph.matrices[matrix];double mean=0;float peak=0;
                    for(unsigned i=0;i<m.rows;++i) {const float value=std::abs(captured[m.output+i]);mean+=value;peak=std::max(peak,value);}
                    dense.push_back({{"mean_magnitude",mean/m.rows},{"max_magnitude",peak}});
                }
                nodes.push_back({{"seconds",world.time()},{"control_head_reference_error",error},{"stages",stages},{"dense",dense}});
            }
            ++decisions;
            const auto teacher=autonomous_demonstration(a.observation,world.terrain().space(),body->position,
                world.catalog().attacks.at(kit.attack),AutonomousExercise::Combat);
            Json contacts=Json::array();
            for(unsigned i=0;i<ai::autonomous_actor_rows;++i) {
                const auto &row=a.observation.objects[i];
                if(row[ai::AutoPresent]>0 && row[ai::AutoRelation]<0)
                    contacts.push_back({{"slot",i},{"visible",row[ai::AutoVisible]},{"fru",{row[ai::AutoForward],row[ai::AutoRight],row[ai::AutoUp]}}});
            }
            trace.push_back({{"seconds",world.time()},{"pitch",a.observation.self[ai::AutoPitch]},
                {"model_look",{a.action.look.real(),a.action.look.imag()}},{"teacher_look",{teacher.look.real(),teacher.look.imag()}},
                {"focus",a.action.focus_index},{"teacher_focus",teacher.focus_index},{"weapon_elapsed",a.observation.self[ai::AutoDraw]},
                {"primary_logit",a.output.request_logits[ai::AutoPrimary]},{"release_logit",a.output.request_logits[ai::AutoRelease]},
                {"periods",a.output.clock_periods},{"openness",a.output.clock_openness},{"contacts",contacts}});
        }
        if(!learner.settle() || learner.digest()!=digest || learner.training_updates()!=updates)
            throw std::runtime_error("Frozen trace changed weights");
        fs::create_directories(output.parent_path());std::ofstream(output)<<Json{{"class",argv[4]},{"digest",digest},
            {"unchanged",true},{"metrics",episode->metrics()},{"trace",trace},{"node_diagnostics",nodes}}.dump(2)<<'\n';
        return 0;
    } catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
