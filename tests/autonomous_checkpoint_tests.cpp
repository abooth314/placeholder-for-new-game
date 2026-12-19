#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
using namespace curved::combat_ai;
namespace fs=std::filesystem;
namespace {
void require(bool ok,const char *message) { if(!ok) throw std::runtime_error(message); }
void radial_sampler() {
    AutonomousObservation observation;observation.trigger_mask=1U<<AutoUse;
    AutonomousOutput output;
    auto &radial=output.heads[2+autonomous_weapons+AutoUse];
    std::mt19937 random(4831);AutonomousBehavior behavior;
    radial={2,0};
    require(!sample_autonomous_action(observation,output,false,false,autonomous_none,random,behavior).pressed(AutoUse),
            "Exact radial threshold must remain released in Frozen mode");
    radial={0,-2.001f};
    require(sample_autonomous_action(observation,output,false,false,autonomous_none,random,behavior).pressed(AutoUse),
            "Radial phase changed the strict magnitude-squared threshold");
    require(autonomous_trigger_probability({0,0})<.0025f &&
            std::abs(autonomous_trigger_probability({std::sqrt(2.5f),0})-.09534946f)<1e-6f &&
            autonomous_trigger_probability({4,0})>.997f && autonomous_trigger_probability({2,0})==.5f,
            "Steep radial probability or neutral threshold changed");
    require(std::abs(autonomous_trigger_probability({1,2})-1.f/(1.f+std::exp(-1.5f)))<1e-6f &&
            autonomous_trigger_probability({1,2})==autonomous_trigger_probability({-2,1}),
            "Binary action score must be phase-independent magnitude squared");
    constexpr unsigned samples=40000;
    for(float radius:{0.f,4.f}) {
        radial={radius,0};unsigned pressed=0;
        for(unsigned i=0;i<samples;++i) {
            const auto action=sample_autonomous_action(observation,output,true,false,autonomous_none,random,behavior);
            pressed+=action.pressed(AutoUse);
            if(i<64) {
                const float p=autonomous_trigger_probability(radial);
                float expected=std::log(action.pressed(AutoUse)?p:1-p);
                for(float control:behavior.controls)
                    expected+=-.5f*(control/.35f)*(control/.35f)-std::log(.35f*std::sqrt(2*3.14159265358979323846f));
                require(std::abs(expected-behavior.log_probability)<2e-5f,"Recorded behavior probability disagrees with chosen radial action");
            }
        }
        require(std::abs(static_cast<float>(pressed)/samples-autonomous_trigger_probability(radial))<.0015f,
                "Learn radial sampling frequency disagrees with its stored Bernoulli law");
    }
    std::cout<<"PASS strict radial threshold, low/high Learn probability and sampled behavior density\n";
}
class ArchiveCompute final:public Compute {
  public:
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override {return false;}
    Poll read_inference(std::span<NetworkOutput>) override {return Poll::Failed;}
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override {return false;}
    Poll read_training(Weights &) override {return Poll::Failed;}
    std::string_view device() const override {return "Archive lifecycle fixture";}
    bool submit_autonomous_inference(std::span<const ModelBank>,std::span<const AutonomousInput> input) override {
        pending=input.size();return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> output) override {
        if(output.size()!=pending) return Poll::Failed;
        for(auto &row:output) row={};pending=0;return Poll::Ready;
    }
  private:
    std::size_t pending=0;
};
void archive_lifecycle(const Profiles &profiles) {
    Learner learner(profiles,{},std::make_unique<ArchiveCompute>(),{.weights=WeightSet::AutonomousComplex});
    learner.mode(Mode::Learn);
    Sample sample;sample.actor=37;sample.faction=0;sample.autonomous_observation.trigger_mask=0;
    learner.tick(3,std::span(&sample,1));learner.tick(4,{});
    const auto *choice=learner.last_choice(sample.actor);
    require(choice && choice->credit,"Archive fixture did not produce a real sampled command");
    const Credit command=choice->credit;
    const auto active=learner.retain_objective_credit(command,ObjectiveRetention::Goal);
    const auto pending=learner.retain_objective_credit(active,ObjectiveRetention::Outcome);
    require(active && pending.serial==active.serial,"Matching goal/outcome pins duplicated a snapshot");
    require(learner.release_objective_credit(active,ObjectiveRetention::Goal),"Active goal pin could not be released");
    require(learner.reward(pending,.5f),"Releasing goal ownership invalidated the independent outcome pin");
    learner.retain_objective_credit(active,ObjectiveRetention::Goal);
    require(learner.release_objective_credit(pending,ObjectiveRetention::Outcome),"Independent outcome pin could not be released");
    Credit latest;
    for(unsigned i=0;i<600;++i) latest=learner.retain_objective_credit(command);
    require(learner.stats().objective_archive_records==512 && learner.stats().objective_archive_evictions>0,
            "Objective snapshot archive did not enforce its hard per-class ceiling");
    require(learner.reward(active,.5f),"Archive overflow evicted the active long-lived goal");
    require(learner.release_objective_credit(active,ObjectiveRetention::Goal),"Long-lived goal could not end");
    learner.retain_objective_credit(command);
    require(!learner.reward(active,.5f),"Released old goal was not reclaimed at the hard archive ceiling");
    require(learner.reward(latest,.5f),"Archive reclamation removed a recent pending outcome");
    std::cout<<"PASS bounded 512/class objective archive, independent pins, long-lived goal protection and release reclamation\n";
}
class ReplayMixCompute final:public Compute {
  public:
    bool enabled=false,busy=false;
    bool shared=true,grokfast=false,mutate=false,reject=false;
    const ModelWeights *observed=nullptr;
    std::vector<float> candidate;
    std::array<unsigned,classes> archived{};
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override {return false;}
    Poll read_inference(std::span<NetworkOutput>) override {return Poll::Failed;}
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override {return false;}
    Poll read_training(Weights &) override {return Poll::Failed;}
    std::string_view device() const override {return "Per-class replay mix fixture";}
    void configure_autonomous_training(bool sharing,bool averaging) override {shared=sharing;grokfast=averaging;}
    bool submit_autonomous_inference(std::span<const ModelBank> banks,std::span<const AutonomousInput>) override {
        observed=banks[0].expanded;return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> output) override {
        for(auto &row:output) row={};return Poll::Ready;
    }
    bool submit_autonomous_training(std::span<const float> weights,const AutonomousSequence &batch,unsigned role,std::uint64_t) override {
        if(!enabled) return false;
        candidate.assign(weights.begin(),weights.end());busy=true;
        if(mutate) for(auto &value:candidate) value+=.00001f;
        if(reject) candidate[0]=std::numeric_limits<float>::infinity();
        archived[role]+=std::ranges::count_if(batch.steps,[](const auto &step){return step.active!=0;})==1;
        return true;
    }
    Poll read_autonomous_training(std::span<float> weights) override {
        if(!busy) return Poll::Failed;
        std::ranges::copy(candidate,weights.begin());busy=false;return Poll::Ready;
    }
};
void per_class_replay_mix(const Profiles &profiles) {
    auto backend=std::make_unique<ReplayMixCompute>();auto *compute=backend.get();
    Learner learner(profiles,{},std::move(backend),{.weights=WeightSet::AutonomousComplex});
    learner.mode(Mode::Learn);learner.set_fast_forward(true);
    std::array<Sample,2> samples{};
    for(unsigned role=0;role<samples.size();++role) {
        samples[role].actor=37+role;samples[role].faction=0;samples[role].input.model=role;
        samples[role].autonomous_observation.trigger_mask=0;
    }
    std::uint64_t tick=0;
    for(unsigned n=0;n<80;++n) learner.tick(tick+=3,samples);
    for(const auto &sample:samples) {
        const auto *choice=learner.last_choice(sample.actor);
        require(choice && choice->credit,"Replay mix fixture did not produce a sampled control");
        const auto credit=learner.retain_objective_credit(choice->credit);
        require(credit && learner.reward(credit,1.f),"Replay mix fixture could not retain a native outcome");
    }
    compute->enabled=true;
    for(unsigned n=0;n<40 && learner.stats().gpu_updates<16;++n) learner.tick(tick+=30,samples);
    require(learner.stats().updates[0]==8 && learner.stats().updates[1]==8 && compute->archived[0]==2 && compute->archived[1]==2,
            "Each active class must train an archived native outcome every fourth accepted batch, independent of class-count parity");
    std::cout<<"PASS balanced archived-outcome replay with two active classes (2 of 8 batches each)\n";
}
void independent_models(const Profiles &profiles,const fs::path &fixture) {
    std::uint64_t fresh=0;
    {
        auto baseline=std::make_unique<ModelWeights>(combat_model(WeightSet::AutonomousComplex));
        initialize_model_weights(WeightSet::AutonomousComplex,*baseline);fresh=model_digest(*baseline);
    }
    for(auto family:{WeightSet::AutonomousComplexIndependent,WeightSet::AutonomousComplexIndependentGrokfast}) {
        const auto &spec=combat_model(family);
        require(autonomous_family(family) && spec.gpu_supported() && spec.gpu_required() && !spec.shared &&
            spec.shared_parameters()==0 && spec.total_parameters()==90124874 && spec.learning_rate_scale()==.35f,
            "Independent architecture or matched legacy scale differs");
        auto bank=std::make_unique<ModelWeights>(spec);initialize_model_weights(family,*bank);
        require(model_digest(*bank)==fresh,"Fresh independent family did not match baseline initialization");
        for(unsigned role=0;role<classes;++role) (*bank)[role][19]=.125f+.01f*role;
        const auto digest=model_digest(*bank);
        const auto path=fixture/spec.filename;
        CheckpointProgress progress{.trained=1};progress.updates[0]=17;
        save_model_checkpoint(path,profiles,family,*bank,progress);
        require(fs::file_size(path)==88ULL+4ULL*spec.total_parameters(),"Independent checkpoint did not store complete class banks");
        for(unsigned role=0;role<classes;++role) std::ranges::fill((*bank)[role],0.f);
        const auto restored=read_model_checkpoint(path,profiles,family,*bank);
        require(restored && restored->progress.updates==progress.updates && model_digest(*bank)==digest,
            "Independent checkpoint weights/progress did not round-trip exactly");
        for(auto other:{WeightSet::AutonomousComplex,WeightSet::AutonomousComplexIndependent,WeightSet::AutonomousComplexIndependentGrokfast}) {
            if(other==family) continue;
            require(!read_model_checkpoint(path,profiles,other,*bank) && model_digest(*bank)==digest,
                "Another family accepted or mutated an incompatible checkpoint");
        }
        bank.reset();
        auto backend=std::make_unique<ReplayMixCompute>();auto *compute=backend.get();
        Learner learner(profiles,{},std::move(backend),{.weights=family});
        require(!compute->shared && compute->grokfast==spec.grokfast,"Learner did not configure independent GPU behavior");
        learner.mode(Mode::Learn);learner.set_fast_forward(true);
        Sample sample;sample.actor=37;sample.faction=0;sample.input.model=0;
        std::uint64_t tick=0;
        for(unsigned n=0;n<80;++n) learner.tick(tick+=3,std::span(&sample,1));
        std::array<std::uint64_t,classes> before{};
        for(unsigned role=0;role<classes;++role) before[role]=hash_bytes(std::as_bytes((*compute->observed)[role]));
        const auto digest_before=learner.digest();
        require(learner.digest()==digest_before && digest_before==model_digest(*compute->observed),
            "Repeated learner digests must match the complete current model bank");
        compute->enabled=compute->mutate=true;
        for(unsigned n=0;n<40 && learner.stats().updates[0]<17;++n) learner.tick(tick+=30,std::span(&sample,1));
        require(learner.settle() && learner.stats().updates[0]>=17,"Independent class failed to learn through target refresh");
        for(unsigned role=0;role<classes;++role) {
            const auto after=hash_bytes(std::as_bytes((*compute->observed)[role]));
            require(role==0?after!=before[role]:after==before[role] && learner.stats().updates[role]==0,
                "Learner published an independent batch into another class bank/progress");
        }
        const auto digest_after=learner.digest();
        require(digest_after!=digest_before && learner.digest()==digest_after && digest_after==model_digest(*compute->observed),
            "An accepted class update must invalidate the cached full-bank digest");
        compute->reject=true;
        const auto rejected_before=learner.stats().rejected_updates;
        for(unsigned n=0;n<6 && learner.stats().rejected_updates==rejected_before;++n)
            learner.tick(tick+=30,std::span(&sample,1));
        require(learner.settle() && learner.stats().rejected_updates>rejected_before &&
            learner.digest()==digest_after && learner.digest()==model_digest(*compute->observed),
            "Rejected training must preserve both current weights and their digest");
        learner.mode(Mode::Frozen);
        require(learner.digest()==digest_after,"Changing playback mode must preserve the model digest");
        std::cout<<"PASS "<<weight_set_name(family)<<" matched fresh seed, exact checkpoint/identity, full-bank learner isolation over 17 updates\n";
    }
}
}
int main(int argc,char **argv) {
    try {
        radial_sampler();
        if(argc==2 && std::string_view(argv[1])=="--sampler") return 0;
        require(argc==3,"Expected repository root and task-owned fixture directory");
        const fs::path root=fs::weakly_canonical(fs::absolute(argv[1])),fixture=fs::weakly_canonical(fs::absolute(argv[2]));
        const auto relative=fixture.lexically_relative(root/"out");
        require(!relative.empty() && !relative.is_absolute() && std::ranges::none_of(relative,[](const auto &part){return part=="..";}),
                "Fixture must remain under repository out");
        fs::create_directories(fixture);
        const auto profiles=load_profiles(root/"assets/core/combat_ai.lua");
        const auto &spec=combat_model(WeightSet::AutonomousComplex);
        require(spec.parameters_per_class()==2*6437491U && spec.total_parameters()==2*12311077U,"Autonomous coefficient accounting changed");
        require(spec.shared_parameters()==2*5458560U && spec.private_parameters()==2*978931U,"Autonomous shared/class accounting changed");
        require(combat_model(WeightSet::Standard).version==0x4357414900000015ULL,"Legacy compact checkpoint version changed");
        auto original=std::make_unique<ModelWeights>(spec);
        initialize_model_weights(WeightSet::AutonomousComplex,*original);
        for(unsigned role=0;role<classes;++role) {
            const auto physical=(*original)[role].subspan(2*AutonomousLayout::head_offset,4*(AutonomousLayout::fast+1));
            require(std::ranges::all_of(physical,[](float value){return value==0.f;}),
                    "Fresh physical control means must be neutral for every perception and recurrent state");
            for(unsigned i=0;i<autonomous_triggers;++i) {
                const auto first=2*(AutonomousLayout::head_offset+(2+autonomous_weapons+i)*(AutonomousLayout::fast+1));
                const auto at=first+2*AutonomousLayout::fast;
                require(std::ranges::all_of((*original)[role].subspan(first,2*AutonomousLayout::fast),[](float value){return value==0.f;}) &&
                        std::abs((*original)[role][at]*(*original)[role][at]+(*original)[role][at+1]*(*original)[role][at+1]-2.5f)<1e-6f,
                        "Fresh button exploration must be independent of random perception with score 2.5");
            }
        }
        constexpr unsigned shared=AutonomousLayout::fusion_offset+19;
        constexpr unsigned private_index=AutonomousLayout::residual_offset+1024*1025+17;
        require(!AutonomousLayout::private_parameter(shared) && AutonomousLayout::private_parameter(private_index),"Partition fixture is invalid");
        const auto class_one=(*original)[1][2*private_index];
        (*original)[0][2*shared]=.125f;(*original)[0][2*shared+1]=-.375f;
        (*original)[0][2*private_index]=.625f;
        publish_shared_weights(*original,0,spec.size);
        require((*original)[1][2*shared]==.125f && (*original)[1][2*shared+1]==-.375f,"Shared FP32 pairs were not published");
        require((*original)[1][2*private_index]==class_one,"Shared publication overwrote class-private coefficients");
        CheckpointProgress progress;progress.trained=3;progress.updates[0]=17;progress.updates[1]=9;
        const auto checkpoint=fixture/"autonomous-v1.bin";
        save_model_checkpoint(checkpoint,profiles,WeightSet::AutonomousComplex,*original,progress);
        auto restored=std::make_unique<ModelWeights>(spec);
        const auto loaded=read_model_checkpoint(checkpoint,profiles,WeightSet::AutonomousComplex,*restored);
        require(loaded && loaded->version==spec.version && loaded->progress.updates==progress.updates,"Autonomous progress did not round-trip");
        require(model_digest(*original)==model_digest(*restored),"Autonomous FP32 weights did not round-trip exactly");
        auto compact=std::make_unique<ModelWeights>(combat_model(WeightSet::Standard));initialize_model_weights(WeightSet::Standard,*compact);
        const auto compact_digest=model_digest(*compact);
        require(!read_model_checkpoint(checkpoint,profiles,WeightSet::Standard,*compact),"Compact model accepted autonomous checkpoint");
        require(model_digest(*compact)==compact_digest,"Rejected autonomous checkpoint mutated compact weights");
        const auto legacy=fixture/"compact-v21.bin";
        save_model_checkpoint(legacy,profiles,WeightSet::Standard,*compact,{});
        require(!read_model_checkpoint(legacy,profiles,WeightSet::AutonomousComplex,*restored),"Autonomous model accepted a legacy checkpoint");
        {
            std::fstream bytes(checkpoint,std::ios::binary|std::ios::in|std::ios::out);
            bytes.seekg(-1,std::ios::end);char value=0;bytes.read(&value,1);value^=1;
            bytes.seekp(-1,std::ios::end);bytes.write(&value,1);
        }
        require(!read_model_checkpoint(checkpoint,profiles,WeightSet::AutonomousComplex,*restored),"Corrupted payload digest was accepted");
        std::cout<<"PASS autonomous FP32 exact checkpoint, progress, class partition, legacy isolation and corruption rejection\n";
        original.reset();restored.reset();
        independent_models(profiles,fixture);
        archive_lifecycle(profiles);
        per_class_replay_mix(profiles);
        return 0;
    } catch(const std::exception &error) { std::cerr<<"FAIL autonomous checkpoint: "<<error.what()<<'\n';return 1; }
}
