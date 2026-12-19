#include "ai/combat_learner.hpp"
#include <sstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
namespace ai=curved::combat_ai;
void require(bool value,const char *message){if(!value)throw std::runtime_error(message);}
template<class F>void rejects(F action,const char *message){bool threw=false;try{action();}catch(const std::exception&){threw=true;}require(threw,message);}

class ExternalContractCompute final:public ai::Compute {
public:
    bool capable=true,submit_fails=false,read_fails=false,pending=false,wrong_schema=false;
    unsigned training_calls=0,training_configuration_calls=0;
    std::vector<float> incoming;
    ai::AutonomousOutput output{};
    bool external_typed_inference_only_supported()const override{return capable;}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>)override{throw std::runtime_error("Unexpected legacy inference");}
    ai::Poll read_inference(std::span<ai::NetworkOutput>)override{return ai::Poll::Failed;}
    bool submit_training(const ai::Weights&,const ai::Weights&,std::span<const ai::Sequence>)override{++training_calls;return false;}
    ai::Poll read_training(ai::Weights&)override{return ai::Poll::Failed;}
    void prepare_training()override{++training_calls;}
    void configure_autonomous_training(bool,bool)override{++training_configuration_calls;}
    std::string_view device()const override{return "External CPU contract observer; no native/GPU experiment";}
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> inputs)override {
        require(!pending&&inputs.size()==1,"Unexpected external contract batch");
        require(!banks.empty()&&banks[0].externally_backed&&!banks[0].expanded&&!banks[0].models,"External descriptor contains a coefficient pointer");
        require(inputs[0].model==1,"Typed class changed through metadata bank");
        if(submit_fails)return false;
        incoming.push_back(inputs[0].memory[0]);output={};output.typed_clocked=true;output.memory=inputs[0].memory;output.memory[0]+=1;
        output.request_logits.fill(-8);output.focus_logits.fill(-1.e30f);output.goal_logits.fill(-1.e30f);
        output.focus_logits[ai::autonomous_none]=output.goal_logits[ai::autonomous_none]=0;
        pending=true;return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> outputs)override {
        require(pending&&outputs.size()==1,"Unexpected external read");pending=false;
        if(read_fails)return ai::Poll::Failed;
        outputs[0]=output;if(wrong_schema)outputs[0].typed_clocked=false;
        return ai::Poll::Ready;
    }
};
ai::LearnerOptions external_options(){ai::LearnerOptions o;o.weights=ai::WeightSet::AutonomousTypedClocked;o.external_typed_inference_only=true;return o;}
}

// Root may link this helper into its existing contract target. No main/native/GPU work.
void typed_external_inference_tests(){
    namespace ai=curved::combat_ai;
    const auto &typed=ai::combat_model(ai::WeightSet::AutonomousTypedClocked);
    // ModelWeights' variant reserves inline compact-model storage even when
    // its active alternative is MetadataOnly. Keep these test fixtures off
    // the bounded Windows thread stack, as the real Learner implementation does.
    auto metadata_owner=std::make_unique<ai::ModelWeights>(typed,ai::ModelWeightAllocation::MetadataOnly);
    auto &metadata=*metadata_owner;
    require(metadata.metadata_only()&&metadata.allocated_float_count()==0,"Metadata-only allocated coefficients");
    const auto &constant=metadata;
    rejects([&]{(void)metadata[0];},"Mutable coefficient access accepted metadata");
    rejects([&]{(void)constant[0];},"Const coefficient access accepted metadata");
    rejects([&]{(void)metadata.compact();},"Compact inspection accepted metadata");
    rejects([&]{(void)ai::model_digest(metadata);},"Empty metadata masqueraded as policy digest");
    rejects([&]{std::istringstream in;ai::read_checkpoint_weights(in,typed,metadata,{});},"Metadata checkpoint import accepted");
    rejects([&]{std::ostringstream out;ai::write_checkpoint(out,typed,metadata,0,{});},"Metadata checkpoint export accepted");
    const auto &standard=ai::combat_model(ai::WeightSet::Standard);
    auto normal_owner=std::make_unique<ai::ModelWeights>(standard);auto &normal=*normal_owner;
    require(!normal.metadata_only()&&normal.allocated_float_count()==std::size_t(ai::classes)*standard.parameters_per_class(),"Default coefficient allocation changed");
    ai::ModelBank descriptor{};require(!descriptor.externally_backed&&!descriptor.models&&!descriptor.expanded,"Normal bank default changed");

    rejects([&]{auto c=std::make_unique<ExternalContractCompute>();c->capable=false;ai::Learner x({}, {},std::move(c),external_options());},"External option accepted incompatible backend");
    rejects([&]{ai::Learner x({}, {},{},external_options());},"External option accepted missing backend");
    rejects([&]{ai::Learner x({},"forbidden-checkpoint",std::make_unique<ExternalContractCompute>(),external_options());},"External option accepted checkpoint");
    rejects([&]{auto o=external_options();o.seed_checkpoint="forbidden-import";ai::Learner x({}, {},std::make_unique<ExternalContractCompute>(),o);},"External option accepted seed import");
    rejects([&]{auto o=external_options();o.weights=ai::WeightSet::Standard;ai::Learner x({}, {},std::make_unique<ExternalContractCompute>(),o);},"External option accepted nonTyped spec");
    rejects([&]{auto o=external_options();o.initialization_seed=3;ai::Learner x({}, {},std::make_unique<ExternalContractCompute>(),o);},"External option silently ignored initialization control");
    rejects([&]{ai::LearnerOptions o;o.weights=ai::WeightSet::AutonomousTypedClocked;o.typed_controls.body_idle_radius=1.3f;
        ai::Learner x({},"unversioned-checkpoint",std::make_unique<ExternalContractCompute>(),o);},"Experimental decoder silently loaded an unversioned checkpoint");
    rejects([&]{ai::LearnerOptions o;o.weights=ai::WeightSet::AutonomousTypedClocked;o.typed_controls.body_idle_radius=1.3f;o.seed_checkpoint="unversioned-seed";
        ai::Learner x({}, {},std::make_unique<ExternalContractCompute>(),o);},"Experimental decoder silently loaded an unversioned seed");
    {
        // Backend capability alone does not enable the option. Compact defaults
        // exercise the ordinary constructor without allocating a full Typed bank.
        ai::Learner ordinary({}, {},std::make_unique<ExternalContractCompute>());
        require(ordinary.weight_set()==ai::WeightSet::Standard,"Capability alone changed default model");
        require(ordinary.local_weight_float_count()==2*std::size_t(ai::classes)*standard.parameters_per_class(),"Ordinary online/target storage changed");
        require(ordinary.digest()!=0&&ordinary.save(),"Ordinary digest/save behavior changed");
    }
    auto compute=std::make_unique<ExternalContractCompute>();auto *observer=compute.get();
    ai::Learner learner({}, {},std::move(compute),external_options());
    require(learner.local_weight_float_count()==0,"External constructor allocated local banks");
    learner.mode(ai::Mode::Frozen);ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
    learner.configure_factions(modes,true);require(learner.weight_set()==ai::WeightSet::AutonomousTypedClocked,"External mode changed Typed identity");
    require(learner.local_weight_float_count()==0,"External Frozen faction created coefficient snapshots");
    rejects([&]{learner.mode(ai::Mode::Learn);},"External mode accepted Learn");
    auto invalid=modes;invalid[0]=ai::Mode::Learn;
    rejects([&]{learner.configure_factions(invalid,true);},"External mode accepted Learn faction");
    require(learner.mode(0)==ai::Mode::Frozen,"Rejected Learn mutated frozen configuration");
    rejects([&]{learner.prepare_training();},"External mode prepared training");
    rejects([&]{learner.demonstration_replay_period(1,4);},"External mode configured replay training");
    rejects([&]{(void)learner.save();},"External mode silently saved empty checkpoint");
    rejects([&]{(void)learner.digest();},"External mode returned dummy policy digest");
    rejects([&]{learner.inspect_actor(1);},"External mode accepted weight inspection");
    rejects([&]{(void)learner.inspection();},"External mode exposed local inspection");
    learner.set_fast_forward(true);ai::Sample sample{};sample.actor=1;sample.faction=0;sample.input.model=1;sample.autonomous_observation.trigger_mask=0;
    sample.autonomous_observation.typed.self.valid=1;sample.autonomous_observation.self[ai::AutoClass]=1;
    learner.tick(3,std::span(&sample,1));learner.tick(6,std::span(&sample,1));
    require(observer->incoming==std::vector<float>({0,1}),"External path broke recurrent publication/continuity");
    const auto *choice=learner.last_choice(1);require(choice&&choice->autonomous&&choice->autonomous->semantic_requests==0,"External path bypassed Typed Frozen decoding");
    learner.end_world();learner.tick(9,std::span(&sample,1));
    require(observer->incoming==std::vector<float>({0,1,0}),"External path leaked memory between worlds");
    require(observer->training_calls==0&&observer->training_configuration_calls==0&&learner.training_updates()==0&&learner.local_weight_float_count()==0,"External path called training or allocated coefficients");
    observer->submit_fails=true;rejects([&]{learner.tick(12,std::span(&sample,1));},"External submit failure silently fell back");
    auto failed=std::make_unique<ExternalContractCompute>();failed->read_fails=true;
    ai::Learner failed_read({}, {},std::move(failed),external_options());failed_read.mode(ai::Mode::Frozen);failed_read.set_fast_forward(true);
    rejects([&]{failed_read.tick(3,std::span(&sample,1));},"External read failure silently fell back");
    auto wrong=std::make_unique<ExternalContractCompute>();wrong->wrong_schema=true;
    ai::Learner untyped({}, {},std::move(wrong),external_options());untyped.mode(ai::Mode::Frozen);untyped.set_fast_forward(true);
    rejects([&]{untyped.tick(3,std::span(&sample,1));},"External backend passed a legacy output off as Typed");
    require(!untyped.last_choice(sample.actor) || !untyped.last_choice(sample.actor)->autonomous,
            "Unvalidated external output became a command");
}
