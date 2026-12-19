#include "app/typed_gpu.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace ai=curved::combat_ai;
void require(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
ai::AutonomousOutput infer(ai::Compute &gpu,std::span<const float> weights,std::uint64_t revision,const ai::AutonomousInput &input){
    require(gpu.submit_autonomous_weights_inference(weights,revision,std::span(&input,1)),"Raw bank inference rejected");
    ai::AutonomousOutput result;const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    for(;;){const auto state=gpu.read_autonomous_inference(std::span(&result,1));if(state==ai::Poll::Ready)return result;
        require(state==ai::Poll::Busy&&std::chrono::steady_clock::now()<deadline,"Raw bank inference failed or timed out");std::this_thread::yield();}
}
void exact(const ai::AutonomousOutput &a,const ai::AutonomousOutput &b){
    require(a.typed_clocked&&b.typed_clocked&&a.heads==b.heads&&a.request_logits==b.request_logits&&a.focus_logits==b.focus_logits&&
        a.goal_logits==b.goal_logits&&a.memory==b.memory&&a.clock_periods==b.clock_periods&&a.clock_openness==b.clock_openness,"Resident bank changed outputs or recurrent state");
}
int main(){try{
    std::vector<float> a(ai::TypedLayout::real_parameters),b(a.size());ai::initialize_typed_weights(a,618031);ai::initialize_typed_weights(b,718031);
    std::string error;curved::TypedLabOptions options;options.allow_secondary_raw_bank=true;
    auto cached=curved::make_typed_gpu(error,false,{},ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,options);require(bool(cached),error.c_str());
    auto golden=curved::make_typed_gpu(error,false,{},ai::TypedClockMode::EveryDecision);require(bool(golden),error.c_str());
    ai::AutonomousInput in;in.model=1;in.observation.self[ai::AutoLookRateLimit]=4.7f;in.observation.typed.self.valid=1;
    in.observation.objects[0][ai::AutoPresent]=in.observation.objects[0][ai::AutoFocusEligible]=in.observation.objects[0][ai::AutoGoalEligible]=1;
    in.observation.typed.objects[0].valid=in.observation.typed.objects[0].direction_known=1;
    auto unsupported=in;unsupported.model+=ai::classes;
    require(!golden->submit_autonomous_weights_inference(a,1,std::span(&unsupported,1)),"Ordinary factory accepted experimental raw bank");
    ai::AutonomousMemory memory_a{},memory_b{};std::uint64_t revision_a=11,revision_b=12,golden_revision=100;
    for(unsigned frame=0;frame<6;++frame){
        in.observation.self[ai::AutoPitch]=.1f*frame;in.observation.objects[0][ai::AutoForward]=4+frame;
        in.observation.objects[0][ai::AutoRight]=.25f*frame;
        if(frame==3){const auto &head=ai::typed_graph.matrices[ai::typed_graph.head_matrix];a[2*(head.weights+head.columns)]+=.125f;++revision_a;}
        for(unsigned bank=0;bank<2;++bank){in.model=1;in.memory=bank?memory_b:memory_a;const auto &weights=bank?b:a;
            const auto expected=infer(*golden,weights,++golden_revision,in);auto resident_input=in;resident_input.model+=bank*ai::classes;
            const auto actual=infer(*cached,weights,bank?revision_b:revision_a,resident_input);exact(actual,expected);
            (bank?memory_b:memory_a)=actual.memory;
        }
    }
    require(cached->autonomous_allocated_bytes()>golden->autonomous_allocated_bytes(),"Secondary resident allocation was not retained");
    std::cout<<"PASS two resident raw banks: exact heads, pointers, requests, memory and clocks; isolated revisions and default rejection\n";return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
