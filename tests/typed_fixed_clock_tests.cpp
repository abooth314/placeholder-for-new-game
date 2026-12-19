#include "app/typed_gpu.hpp"
#include "ai/combat_checkpoints.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool yes,const char *message){if(!yes)throw std::runtime_error(message);}
template<class F> void wait(F poll){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);
    for(;;){const auto p=poll();if(p==Poll::Ready)return;
        require(p==Poll::Busy,"Fixed-clock GPU operation failed");
        require(std::chrono::steady_clock::now()<deadline,"Fixed-clock GPU operation timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
AutonomousInput fixture(unsigned role){
    AutonomousInput in;in.model=role;auto &o=in.observation;
    o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;
    o.self[AutoYaw]=.37f;o.self[AutoPitch]=-.21f;o.self[AutoLookRateLimit]=4;o.typed.self.valid=1;
    o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
    o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;
    o.objects[0][AutoForward]=8;o.objects[0][AutoRight]=-3;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;
    o.typed.objects[0].identity=(1ULL<<55)+123;
    for(unsigned i=0;i<4*typed_state_cells;++i)in.memory[i]=.07f*std::sin(i*.17f);
    in.memory[4*typed_state_cells]=.13f;in.memory[4*typed_state_cells+1]=.77f;return in;
}
float error(const AutonomousOutput &a,const AutonomousOutput &b){
    float maximum=0;const auto scalar=[&](float x,float y){
        require(std::isfinite(x)&&std::isfinite(y),"Nonfinite fixed-clock output");
        if(x< -1.e20f&&y< -1.e20f)return;
        maximum=std::max(maximum,std::abs(x-y));};
    for(unsigned i=0;i<a.heads.size();++i){scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag());}
    for(unsigned i=0;i<65;++i){scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]);}
    for(unsigned i=0;i<typed_requests;++i)scalar(a.request_logits[i],b.request_logits[i]);
    for(unsigned i=0;i<typed_state_floats;++i)scalar(a.memory[i],b.memory[i]);
    for(unsigned i=0;i<2;++i){scalar(a.clock_periods[i],b.clock_periods[i]);scalar(a.clock_openness[i],b.clock_openness[i]);}
    return maximum;
}
double controls_loss(std::span<const float> w,const AutonomousSequence &sequence){
    AutonomousInput in=fixture(1);in.memory=sequence.initial_memory;double loss=0;
    for(unsigned t=0;t<autonomous_burn_in+autonomous_learn_steps;++t){
        const auto &s=sequence.steps[t];if(!s.active)continue;in.observation=s.observation;
        const auto out=typed_reference(w,in,{},TypedClockMode::EveryDecision);in.memory=out.memory;
        if(t<autonomous_burn_in)continue;
        const std::array means{out.heads[0].real(),out.heads[0].imag(),out.heads[1].real(),out.heads[1].imag()};
        for(unsigned i=0;i<4;++i){const double d=means[i]-s.behavior.controls[i];loss+=.5*d*d;}
    }return loss;
}
}
int main(int argc,char **argv){
 try{
    std::cout.setf(std::ios::unitbuf);
    const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);auto bank=std::make_unique<ModelWeights>(spec);
    if(argc==2){
        std::ifstream stream(argv[1],std::ios::binary);require(bool(stream),"Cannot open read-only typed checkpoint");
        const auto header=read_checkpoint_header(stream);require(header.has_value(),"Invalid typed checkpoint header");
        require(read_checkpoint_weights(stream,spec,*bank,*header),"Invalid typed checkpoint weights");
        std::cout<<"Testing exact trained checkpoint weights\n";
    }else initialize_model_weights(WeightSet::AutonomousTypedClocked,*bank,76031U);
    std::string message;auto gpu=curved::make_typed_gpu(message,true,{},TypedClockMode::EveryDecision);
    if(!gpu)throw std::runtime_error(message);gpu->configure_autonomous_training(false,true);
    std::cout<<gpu->device()<<'\n';
    constexpr unsigned clock=2*typed_graph.clock_weights;
    std::array inputs{fixture(1),fixture(2)};std::array<AutonomousOutput,2> outputs;
    float maximum=0;std::uint64_t revision=1;
    for(unsigned decision=0;decision<4;++decision){
        const std::array banks{ModelBank{nullptr,revision,bank.get()}};
        require(gpu->submit_autonomous_inference(banks,inputs),"Fixed-clock inference submission failed");
        wait([&]{return gpu->read_autonomous_inference(outputs);});
        for(unsigned i=0;i<inputs.size();++i){
            const auto cpu=typed_reference((*bank)[inputs[i].model],inputs[i],{},TypedClockMode::EveryDecision);
            maximum=std::max(maximum,error(outputs[i],cpu));
            require(maximum<.01f,"Fixed-clock recurrent CPU/GPU mismatch");
            for(unsigned c=0;c<2;++c){
                require(outputs[i].clock_periods[c]==1&&outputs[i].clock_openness[c]==1,"Fixed mode did not report equal unit clocks");
                require(outputs[i].memory[4*typed_state_cells+c]==inputs[i].memory[4*typed_state_cells+c],"Fixed mode advanced inert phase");
            }
        }
        // Vary both theta components at the *same* input and memory. Parameters
        // must be causally inert, including on the GPU resident-bank revision.
        const auto base=outputs[0];auto w=(*bank)[1];const std::array saved{w[clock],w[clock+1]};
        w[clock]=-8;w[clock+1]=8;++revision;
        const std::array changed{ModelBank{nullptr,revision,bank.get()}};
        require(gpu->submit_autonomous_inference(changed,inputs),"Theta-invariance inference submission failed");
        wait([&]{return gpu->read_autonomous_inference(outputs);});
        require(error(base,outputs[0])==0,"Fixed GPU depends on learned clock parameters");
        w[clock]=saved[0];w[clock+1]=saved[1];++revision;
        for(unsigned i=0;i<inputs.size();++i)inputs[i].memory=outputs[i].memory;
    }
    std::cout<<"Four-decision CPU/GPU maximum difference "<<maximum<<'\n';
    auto sequence=std::make_unique<AutonomousSequence>();sequence->initial_memory=fixture(1).memory;
    for(unsigned t=0;t<autonomous_burn_in+6;++t){
        auto &s=sequence->steps[t];s.active=(t!=autonomous_burn_in+1&&t!=autonomous_burn_in+4);s.supervised=1;
        s.observation=fixture(1).observation;s.behavior.controls={.3f,-.1f,.2f,-.15f};
        s.behavior.semantic_requests=1U<<AutoPrimary;s.behavior.focus=64;s.behavior.goal=64;
    }
    // Scalar finite differences on the clock pair must be exactly zero for
    // this recurrent objective; no division by a near-zero reference signal.
    auto current=(*bank)[1];
    for(unsigned c=0;c<2;++c){const float old=current[clock+c];
        current[clock+c]=old+.01f;const auto plus=controls_loss(current,*sequence);
        current[clock+c]=old-.01f;const auto minus=controls_loss(current,*sequence);
        current[clock+c]=old;require(plus==minus,"Fixed CPU objective has nonzero clock finite difference");}
    const std::array original_clock{current[clock],current[clock+1]};
    const auto neighbor_hash=hash_bytes(std::as_bytes((*bank)[2]));
    std::vector<float> candidate(TypedLayout::real_parameters),repeated(TypedLayout::real_parameters),average(TypedLayout::real_parameters);
    for(unsigned step=0;step<2;++step){
        require(gpu->submit_autonomous_training(current,*sequence,1,revision),"Fixed-clock training submission failed");
        wait([&]{return gpu->read_autonomous_training(candidate);});
        require(valid_model_weights(candidate,spec),"Invalid fixed-clock candidate");
        require(std::memcmp(candidate.data()+clock,original_clock.data(),sizeof(original_clock))==0,"Fixed training changed clock bytes");
        if(step==0){
            require(gpu->read_autonomous_average(1,average),"Unaccepted fixed-clock EMA unavailable");
            require(std::ranges::all_of(average,[](float v){return v==0;}),"Unaccepted fixed update changed persistent EMA");
            // Padding observations must not change carried state or gradients.
            auto &padding=sequence->steps[autonomous_burn_in+1].observation;
            padding.self[AutoYaw]=2.7f;padding.self[AutoPitch]=1.2f;
            require(gpu->submit_autonomous_training(current,*sequence,1,revision),"Padding trial submission failed");
            wait([&]{return gpu->read_autonomous_training(repeated);});
            require(candidate==repeated,"Inactive padding changed fixed-clock training");
        }
        gpu->commit_autonomous_update(++revision);
        require(gpu->read_autonomous_average(1,average),"Fixed-clock EMA unavailable");
        require(average[clock]==0&&average[clock+1]==0,"Fixed-clock EMA acquired a gradient");
        require(!std::equal(candidate.begin(),candidate.end(),current.begin()),"Fixed-clock training did not update nonclock weights");
        std::copy(candidate.begin(),candidate.end(),current.begin());
    }
    require(gpu->read_autonomous_weights(2,repeated),"Neighbor class unavailable");
    require(hash_bytes(std::as_bytes(std::span(repeated)))==neighbor_hash,"Fixed-clock training modified neighboring class");
    std::cout<<"Fixed clocks: recurrent parity, theta invariance, padding, zero derivatives, two accepted updates and class isolation passed\n";
    return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
