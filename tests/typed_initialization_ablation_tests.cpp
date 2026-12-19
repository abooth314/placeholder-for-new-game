#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
namespace {
namespace ai=curved::combat_ai;
unsigned checks=0;
void require(bool value,const char *message) {++checks;if(!value) throw std::runtime_error(message);}
class IdleCompute final:public ai::Compute {
public:
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override{return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override{return ai::Poll::Failed;}
    bool submit_training(const ai::Weights&,const ai::Weights&,std::span<const ai::Sequence>) override{return false;}
    ai::Poll read_training(ai::Weights&) override{return ai::Poll::Failed;}
    std::string_view device() const override{return "Fresh initialization ownership fixture";}
};
void default_mixed() {
    const auto family=ai::WeightSet::AutonomousTypedClocked;const auto &spec=ai::combat_model(family);
    auto bank=std::make_unique<ai::ModelWeights>(spec);
    constexpr std::uint32_t seed=932173;
    ai::initialize_model_weights(family,*bank,seed);
    std::array<std::uint64_t,ai::classes> default_hash{};
    for(unsigned role=0;role<ai::classes;++role) default_hash[role]=ai::hash_bytes(std::as_bytes((*bank)[role]));
    ai::initialize_model_weights(family,*bank,seed,ai::TypedActivation::Mixed);
    for(unsigned role=0;role<ai::classes;++role)
        require(default_hash[role]==ai::hash_bytes(std::as_bytes((*bank)[role])),"Explicit Mixed must preserve every default initialization byte with an explicit seed");
    auto direct=std::make_unique<std::vector<float>>(spec.parameters_per_class());
    for(unsigned role:{0U,1U}) {
        ai::initialize_typed_weights(*direct,seed+983U*role);
        require(std::ranges::equal(*direct,(*bank)[role]),"Wrapper class seed calibration must match the canonical direct initializer");
    }
    require(default_hash[0]!=default_hash[1],"Fresh Typed class banks must initialize independently");
    const auto untouched=(*bank)[1][0];(*bank)[0][0]+=1;
    require((*bank)[1][0]==untouched,"Independent classes cannot alias storage");
}
void variant_wrapper() {
    const auto family=ai::WeightSet::AutonomousTypedClocked;const auto &spec=ai::combat_model(family);
    auto bank=std::make_unique<ai::ModelWeights>(spec);constexpr std::uint32_t seed=517931;
    ai::initialize_model_weights(family,*bank,seed,ai::TypedActivation::Linear);
    auto direct=std::make_unique<std::vector<float>>(spec.parameters_per_class());
    for(unsigned role:{0U,1U}) {
        ai::initialize_typed_weights(*direct,seed+983U*role,ai::TypedActivation::Linear);
        require(std::ranges::equal(*direct,(*bank)[role]),"Activation override must reach each independently seeded Typed class");
    }
    const auto first=ai::hash_bytes(std::as_bytes((*bank)[0]));
    ai::initialize_typed_weights(*direct,seed,ai::TypedActivation::Linear);
    require(first==ai::hash_bytes(std::as_bytes(std::span(*direct))),"Variant initialization must reproduce exactly from its explicit seed");
    require(ai::hash_bytes(std::as_bytes((*bank)[0]))!=ai::hash_bytes(std::as_bytes((*bank)[1])),"Variant override must preserve class isolation");
}
void other_family_rejection() {
    auto bank=std::make_unique<ai::ModelWeights>(ai::combat_model(ai::WeightSet::Standard));
    bool rejected=false;
    try {ai::initialize_model_weights(ai::WeightSet::Standard,*bank,123,ai::TypedActivation::RadialTanh);}
    catch(const std::invalid_argument &) {rejected=true;}
    require(rejected,"Dense initialization override must reject non-Typed model families");
}
void fresh_learner(const std::filesystem::path &root) {
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::make_unique<IdleCompute>(),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.initialization_seed=491739U,
         .initialization_dense_activation=ai::TypedActivation::Cardioid});
    require(learner.checkpoint_status()=="Fresh weights","Explicit fresh initialization cannot report a loaded checkpoint");
    require(learner.training_updates()==0,"Fresh ablation must begin with zero accepted updates");
    require(std::ranges::all_of(learner.stats().updates,[](auto value){return value==0;}),"Fresh initialization cannot inherit class progress");
    require(learner.save() && learner.checkpoint_status()=="Fresh weights","An empty fresh checkpoint path must perform no checkpoint write");
}
}
int main(int argc,char **argv) {
    try {require(argc==2,"Pass repository root");other_family_rejection();default_mixed();variant_wrapper();fresh_learner(argv[1]);
        std::cout<<"typed_initialization_ablation_checks="<<checks<<'\n';return 0;}
    catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
