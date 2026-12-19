#include "app/training_episode.hpp"
#include "app/combat_gpu.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "ai/typed_policy.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>

namespace {
namespace ai=curved::combat_ai;
using Json=nlohmann::json;
Json nonfinite(const ai::AutonomousOutput &out) {
    Json fields=Json::array();
    const auto add=[&](float x,const std::string &name){if(!std::isfinite(x) && fields.size()<16) fields.push_back(name);};
    for(unsigned i=0;i<out.heads.size();++i) {add(out.heads[i].real(),"head.real."+std::to_string(i));add(out.heads[i].imag(),"head.imag."+std::to_string(i));}
    for(unsigned i=0;i<65;++i) {add(out.focus_logits[i],"focus."+std::to_string(i));add(out.goal_logits[i],"goal."+std::to_string(i));}
    for(unsigned i=0;i<ai::typed_requests;++i) add(out.request_logits[i],"request."+std::to_string(i));
    for(unsigned i=0;i<out.clock_periods.size();++i) {
        add(out.clock_periods[i],"clock_period."+std::to_string(i));
        add(out.clock_openness[i],"clock_openness."+std::to_string(i));
    }
    for(unsigned i=0;i<out.memory.size();++i) add(out.memory[i],"memory."+std::to_string(i));
    return fields;
}
class FiniteCompute final:public ai::Compute {
  public:
    std::unique_ptr<ai::Compute> inner;
    std::vector<ai::ModelBank> banks;
    std::vector<ai::AutonomousInput> inputs;
    // This fixture has exactly one native pilot for each humanoid class.
    std::array<unsigned,ai::classes> decisions{};
    std::array<ai::AutonomousMemory,ai::classes> expected_memory{};
    Json report=Json::object();unsigned inferences=0;std::filesystem::path receipt;
    FiniteCompute(std::unique_ptr<ai::Compute> value,std::filesystem::path path):inner(std::move(value)),receipt(std::move(path)) {}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override {return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override {return ai::Poll::Failed;}
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>) override {return false;}
    ai::Poll read_training(ai::Weights &) override {return ai::Poll::Failed;}
    std::string_view device() const override {return inner->device();}
    unsigned autonomous_inference_capacity() const override {return inner->autonomous_inference_capacity();}
    unsigned autonomous_resident_banks() const override {return inner->autonomous_resident_banks();}
    std::uint64_t autonomous_allocated_bytes() const override {return inner->autonomous_allocated_bytes();}
    void configure_autonomous_training(bool shared,bool grokfast) override {inner->configure_autonomous_training(shared,grokfast);}
    bool submit_autonomous_inference(std::span<const ai::ModelBank> b,std::span<const ai::AutonomousInput> in) override {
        for(const auto &input:in) {
            const auto role=input.model%ai::classes;
            if(!ai::valid_typed_native_observation(input.observation,role) || input.memory!=expected_memory[role])
                throw std::runtime_error("Navigation observation, bank or recurrent input mismatch");
        }
        banks.assign(b.begin(),b.end());inputs.assign(in.begin(),in.end());
        if(!inner->submit_autonomous_inference(b,in))throw std::runtime_error("Navigation GPU submission failed");
        return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> out) override {
        const auto result=inner->read_autonomous_inference(out);
        if(result==ai::Poll::Failed)throw std::runtime_error("Navigation GPU readback failed");
        if(result!=ai::Poll::Ready) return result;
        if(out.size()!=inputs.size())throw std::runtime_error("Navigation inference batch size differs");
        ++inferences;
        for(unsigned i=0;i<out.size();++i) {
            auto bad=nonfinite(out[i]);ai::AutonomousBehavior behavior;std::mt19937 random(9832);
            const auto role=inputs[i].model%ai::classes,bank=inputs[i].model/ai::classes;
            if(!out[i].typed_clocked)throw std::runtime_error("Navigation received an untyped output");
            if(bad.empty()) {
                ai::sample_typed_action(inputs[i].observation,out[i],true,true,64,random,behavior);
                if(ai::valid_typed_behavior(inputs[i].observation,behavior)) {
                    expected_memory[role]=out[i].memory;++decisions[role];continue;
                }
            }
            auto packet=std::make_unique<ai::TypedPacket>();ai::encode_typed_observation(inputs[i].observation,*packet);
            Json encoded=Json::array();const auto &schema=ai::typed_feature_schema();
            for(unsigned j=0;j<packet->size();++j) if(!std::isfinite((*packet)[j].real()) || !std::isfinite((*packet)[j].imag())) encoded.push_back(schema[j].name);
            const auto reference=ai::typed_reference((*banks.at(bank).expanded)[role],inputs[i]);
            Json pointers=Json::array();
            for(unsigned row=0;row<=64;++row) if(row==64 || inputs[i].observation.objects[row][ai::AutoPresent]>0)
                pointers.push_back({{"row",row},{"gpu_focus",out[i].focus_logits[row]},{"gpu_goal",out[i].goal_logits[row]},
                    {"cpu_focus",reference.focus_logits[row]},{"cpu_goal",reference.goal_logits[row]}});
            report={{"role",role},{"inference",inferences},{"gpu_nonfinite",bad},{"encoded_nonfinite",encoded},
                {"cpu_nonfinite",nonfinite(reference)},{"behavior_log_probability_finite",std::isfinite(behavior.log_probability)},{"pointers",pointers}};
            std::filesystem::create_directories(receipt.parent_path());std::ofstream(receipt)<<report.dump(2)<<'\n';
            throw std::runtime_error("Native typed navigation produced nonfinite policy output/probability");
        }
        return result;
    }
};
}
int main(int argc,char **argv) {
    using namespace curved;namespace fs=std::filesystem;
    if(argc<3) {std::cerr<<"Expected repository root and JSON receipt path, optionally a checkpoint\n";return 2;}
    const fs::path root=fs::absolute(argv[1]),output=fs::absolute(argv[2]);
    const auto relative=fs::weakly_canonical(output).lexically_relative(fs::weakly_canonical(root/"out"));
    if(relative.empty() || relative.is_absolute() || std::ranges::any_of(relative,[](const auto &part){return part=="..";})) {
        std::cerr<<"Navigation receipt must stay under repository out\n";return 2;
    }
    std::string error;auto compute=make_combat_gpu(error,false,ai::combat_model(ai::WeightSet::AutonomousTypedClocked).size,true);
    if(!compute) {std::cerr<<error<<'\n';return 2;}
    auto wrapper=std::make_unique<FiniteCompute>(std::move(compute),output);auto *probe=wrapper.get();
    try {
        const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
        ai::LearnerOptions options{.weights=ai::WeightSet::AutonomousTypedClocked};
        if(argc>3) options.seed_checkpoint=argv[3];else options.initialization_seed=386031U;
        ai::Learner learner(profiles,{},std::move(wrapper),options);
        const auto digest=learner.digest(),updates=learner.training_updates();
        TrainingEpisodeSpec spec{TrainingLesson::SkillNavigation,1020542888,0,0,0};
        spec.phase=TrainingPhase::Evaluation;spec.demonstrations=false;
        auto episode=make_training_episode(root/"assets",spec,learner);episode->world().set_fast_forward(true);
        while(!episode->finished()) episode->step();
        if(!learner.settle()) throw std::runtime_error("Navigation probe did not settle");
        std::uint64_t total=0;
        for(unsigned role=0;role<ai::classes;++role) {
            if(role!=4 && !probe->decisions[role]) throw std::runtime_error("Navigation skipped a humanoid role");
            total+=probe->decisions[role];
        }
        if(!probe->inferences || learner.stats().missed || total!=learner.stats().gpu_inferences ||
           learner.training_updates()!=updates || learner.digest()!=digest)
            throw std::runtime_error("Navigation lost decisions or changed the frozen bank");
        probe->report={{"passed",true},{"inferences",probe->inferences},{"decisions",total},
            {"decisions_by_role",probe->decisions},{"missed",learner.stats().missed},{"bank_digest_decimal",std::to_string(digest)},
            {"initialization_seed",options.initialization_seed?Json(*options.initialization_seed):Json(nullptr)},
            {"frozen_updates",learner.training_updates()-updates},{"metrics",episode->metrics()}};
        fs::create_directories(output.parent_path());std::ofstream(output)<<probe->report.dump(2)<<'\n';
        std::cout<<"PASS native typed navigation finite policy contract\n";return 0;
    } catch(const std::exception &failure) {
        std::cerr<<failure.what()<<'\n';return 1;
    }
}
