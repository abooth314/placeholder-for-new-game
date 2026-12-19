#include "app/typed_gpu.hpp"
#include "typed_gradient_reference.hpp"
#include "../tools/typed_lab_wait.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

// Numerical qualification only: no gameplay World, assets, checkpoints, or files.
// Invocation: curved_typed_activation_distribution_gpu_tests [--suite
// all|canonical|custom|gradients] [--mask 1..31 (canonical suite only)].
// One GPU context at a time, one raw class bank, at most three host weight spans.
// The full suite compiles 71 short-lived backends, runs two inference decisions
// per backend, and makes one 3-label GPU update + 14 FP64 loss evaluations.
// It occupies ONE coordinated NN slot; run separately from unreserved workers.
namespace {
namespace ai=curved::combat_ai;
using Distribution=ai::TypedActivationDistribution;
using Clock=std::chrono::steady_clock;
constexpr auto &graph=ai::direct_reduced_typed_graph;
constexpr unsigned role=1,decisions=2;
unsigned checks=0,forward_cases=0,gradient_checks=0;
std::uint64_t peak_gpu_bytes=0;

void require(bool value,const char *message) {++checks;if(!value)throw std::runtime_error(message);}
template<class F> void wait_gpu(F poll) {
    const auto deadline=Clock::now()+std::chrono::seconds(240);
    static thread_local curved::activation_lab::PollWait poll_wait(true);
    for(;;) {
        const auto status=poll();if(status==ai::Poll::Ready)return;
        require(status==ai::Poll::Busy,"Custom-count GPU operation failed");
        require(Clock::now()<deadline,"Custom-count GPU operation timed out");
        poll_wait.pause();
    }
}

ai::AutonomousInput fixture(unsigned decision=0) {
    ai::AutonomousInput in;in.model=role;auto &o=in.observation;
    o.self[ai::AutoHealth]=70;o.self[ai::AutoMaxHealth]=100;
    o.self[ai::AutoStamina]=60;o.self[ai::AutoMaxStamina]=100;
    o.self[ai::AutoYaw]=.37f+.03f*std::sin(float(decision)*.7f);
    o.self[ai::AutoPitch]=-.21f+.02f*std::cos(float(decision)*.4f);
    o.self[ai::AutoLookRateLimit]=4;o.typed.self.valid=1;
    o.trigger_mask=(1U<<ai::autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
    o.objects[0][ai::AutoPresent]=o.objects[0][ai::AutoFocusEligible]=o.objects[0][ai::AutoGoalEligible]=1;
    o.objects[0][ai::AutoForward]=8;o.objects[0][ai::AutoRight]=-3;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;
    o.typed.objects[0].identity=123;
    // Poison inactive slabs; only the first stage's disjoint h/c slabs are live.
    for(unsigned i=0;i<4*ai::typed_state_cells;++i)in.memory[i]=7;
    for(unsigned i=0;i<2*ai::typed_width;++i) {
        in.memory[i]=.03f*std::sin(float(i)*.17f);
        in.memory[2*ai::typed_state_cells+i]=.04f*std::cos(float(i)*.19f);
    }
    in.memory[4*ai::typed_state_cells]=.13f;in.memory[4*ai::typed_state_cells+1]=.77f;
    return in;
}

float difference(const ai::AutonomousOutput &a,const ai::AutonomousOutput &b) {
    require(a.typed_clocked&&b.typed_clocked,"Expected typed output identity");
    float maximum=0;
    const auto scalar=[&](float x,float y) {
        require(std::isfinite(x)&&std::isfinite(y),"Nonfinite custom-count output");
        if(x< -1.e20f&&y< -1.e20f)return;
        maximum=std::max(maximum,std::abs(x-y));
    };
    for(unsigned i=0;i<a.heads.size();++i) {
        scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag());
    }
    for(unsigned i=0;i<ai::typed_requests;++i)scalar(a.request_logits[i],b.request_logits[i]);
    for(unsigned i=0;i<65;++i) {scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]);}
    for(unsigned i=0;i<ai::typed_state_floats;++i)scalar(a.memory[i],b.memory[i]);
    for(unsigned i=0;i<2;++i) {scalar(a.clock_periods[i],b.clock_periods[i]);scalar(a.clock_openness[i],b.clock_openness[i]);}
    return maximum;
}

void check_envelope(const ai::AutonomousOutput &out) {
    for(unsigned i=2*ai::typed_width;i<2*ai::typed_state_cells;++i)
        require(out.memory[i]==0&&out.memory[2*ai::typed_state_cells+i]==0,"Inactive recurrent slab was not zero");
    for(unsigned i=0;i<2;++i)
        require(out.memory[4*ai::typed_state_cells+i]==0&&out.clock_periods[i]==0&&out.clock_openness[i]==0,
            "Direct graph exposed inactive clocks");
}

std::unique_ptr<ai::Compute> backend(unsigned mask,const Distribution *distribution,bool training=false) {
    curved::TypedLabOptions options;
    options.aim_only=training;
    if(distribution)options.dense_distribution=*distribution;
    std::string error;
    auto gpu=curved::make_reduced_typed_gpu(error,training,mask,{},true,false,options);
    if(!gpu)throw std::runtime_error(error);
    gpu->configure_autonomous_training(false,true);
    return gpu;
}

ai::AutonomousOutput infer(ai::Compute &gpu,std::span<const float> weights,const ai::AutonomousInput &in) {
    std::array<ai::AutonomousOutput,1> output;
    require(gpu.submit_autonomous_weights_inference(weights,1,std::span(&in,1)),"Custom-count raw inference rejected");
    wait_gpu([&]{return gpu.read_autonomous_inference(output);});
    peak_gpu_bytes=std::max(peak_gpu_bytes,gpu.autonomous_allocated_bytes());
    check_envelope(output[0]);return output[0];
}

void forward_case(std::span<const float> weights,const Distribution &distribution,bool compare_canonical) {
    const auto mask=distribution.support_mask();
    std::array<ai::AutonomousOutput,decisions> original;
    if(compare_canonical) {
        auto gpu=backend(mask,nullptr);auto in=fixture();
        for(unsigned step=0;step<decisions;++step) {
            auto next=fixture(step);next.memory=in.memory;
            original[step]=infer(*gpu,weights,next);in.memory=original[step].memory;
        }
    } // Release the entire original context before constructing the override.
    auto gpu=backend(mask,&distribution);auto in=fixture();float maximum=0,canonical_maximum=0;
    for(unsigned step=0;step<decisions;++step) {
        auto next=fixture(step);next.memory=in.memory;
        const auto actual=infer(*gpu,weights,next);
        const auto expected=ai::reduced_typed_reference(weights,next,mask,{},true,false,ai::TypedInputView::Full,&distribution);
        maximum=std::max(maximum,difference(actual,expected));
        require(maximum<3.e-4f,"Custom-count CPU/GPU recurrent outputs differ");
        if(compare_canonical) {
            canonical_maximum=std::max(canonical_maximum,difference(actual,original[step]));
            require(canonical_maximum<1.e-6f,"Canonical custom counts changed mask-based GPU output");
            if(step==0) {
                const auto historical=ai::reduced_typed_reference(weights,next,mask,{},true);
                require(difference(expected,historical)==0,"Canonical custom counts changed mask-based CPU output");
            }
        }
        in.memory=actual.memory;
    }
    ++forward_cases;
    std::cout<<"forward mask="<<mask<<" counts=";
    for(auto count:distribution.counts())std::cout<<count<<',';
    std::cout<<" cpu_gpu_max="<<maximum<<" canonical_gpu_max="<<canonical_maximum<<'\n';
}

void gradient_case(std::vector<float> &weights) {
    const Distribution distribution(768,{137,211,173,101,146});constexpr unsigned mask=31,learning_rows=3;
    const auto &dense=graph.matrices[0],&lstm=graph.matrices[1],&head=graph.matrices[graph.head_matrix];
    // Increase numerical signal only in this test fixture. Preserve core and
    // use these same coefficients for CPU loss, forward comparisons and GPU.
    for(unsigned row=0;row<2;++row)for(unsigned col=0;col<head.columns;++col) {
        const auto at=2*(head.weights+row*(head.columns+1)+col);weights[at]*=16;weights[at+1]*=16;
    }
    auto sequence=std::make_unique<ai::AutonomousSequence>();sequence->initial_memory=fixture().memory;
    for(unsigned t=0;t<ai::autonomous_burn_in+learning_rows;++t) {
        auto &step=sequence->steps[t];step.active=step.supervised=1;step.observation=fixture(t).observation;
        step.behavior.controls={.3f-.01f*float(t),-.1f+.005f*float(t),0,0};
        step.behavior.focus=step.behavior.goal=64;
    }
    auto gpu=backend(mask,&distribution,true);
    std::vector<float> candidate(weights.size()),average(weights.size());
    require(gpu->submit_autonomous_training(weights,*sequence,role,1),"Custom-count training rejected");
    wait_gpu([&]{return gpu->read_autonomous_training(candidate);});
    require(ai::valid_reduced_typed_weights(candidate,true),"Custom-count training produced invalid weights");
    require(candidate!=weights,"Custom-count optimizer did not update");
    const auto diagnostics=gpu->autonomous_training_diagnostics();
    require(diagnostics.valid&&diagnostics.values[ai::AutoTrainDemonstrationSteps]==learning_rows,"Custom-count learning-row count differs");
    require(gpu->read_autonomous_average(role,average),"Unaccepted gradient readback unavailable");
    require(std::ranges::all_of(average,[](float value){return value==0;}),"Unaccepted custom update changed persistent gradients");
    gpu->commit_autonomous_update(2);
    require(gpu->read_autonomous_average(role,average),"Accepted custom gradient readback unavailable");
    peak_gpu_bytes=std::max(peak_gpu_bytes,gpu->autonomous_allocated_bytes());
    // Release GPU buffers before the CPU-only finite differences below.
    gpu.reset();

    auto detached=fixture();detached.memory=sequence->initial_memory;
    for(unsigned t=0;t<ai::autonomous_burn_in;++t) {
        detached.observation=sequence->steps[t].observation;
        detached.memory=ai::reduced_typed_reference(weights,detached,mask,{},true,false,ai::TypedInputView::Full,&distribution).memory;
    }
    // Capture learning preactivations solely to avoid crossing a CReLU kink
    // with the selected finite-difference step. State at burn-in stays detached.
    std::array<std::vector<std::complex<float>>,learning_rows> nodes;
    auto replay=detached;
    for(unsigned t=0;t<learning_rows;++t) {
        nodes[t].resize(graph.nodes);replay.observation=sequence->steps[ai::autonomous_burn_in+t].observation;
        replay.memory=ai::reduced_typed_reference(weights,replay,mask,nodes[t],true,false,ai::TypedInputView::Full,&distribution).memory;
    }
    constexpr float epsilon=.001f;
    const auto check=[&](unsigned index,const char *label,unsigned row) {
        const float old=weights[index],high=old+epsilon,low=old-epsilon;
        const auto loss=[&](float value) {
            weights[index]=value;
            return typed_test::loss(weights,*sequence,detached,{}, {},ai::TypedActivation::Mixed,graph,mask,
                ai::TypedInputView::Full,true,false,1.,&distribution);
        };
        const double plus=loss(high),minus=loss(low);weights[index]=old;
        const double numerical=(plus-minus)/(double(high)-low),observed=average[index];
        require(std::isfinite(numerical)&&std::isfinite(observed),"Nonfinite custom-count derivative");
        std::cout<<"gradient group="<<label<<" row="<<row<<" part="<<index%2<<" gpu="<<observed<<" fp64="<<numerical<<'\n';
        require(std::abs(observed)>1.e-7,"Custom activation group has no resolved backward signal");
        require(std::abs(numerical)>1.e-7,"Independent loss has no resolved backward signal");
        require(std::abs(observed-numerical)<1.e-7+.04*std::abs(numerical),"Custom-count backward derivative differs from independent FP64 loss");
        ++gradient_checks;
    };
    constexpr std::array names{"radial-tanh","split-silu","crelu","cardioid","linear"};
    unsigned begin=0;
    for(unsigned group=0;group<5;++group) {
        const unsigned end=distribution.end_rows()[group];unsigned selected=0,selected_row=0;double peak=0;
        for(unsigned row=begin;row<end;++row)for(unsigned part=0;part<2;++part) {
            bool smooth=true;
            for(const auto &frame:nodes) {
                const auto z=frame[dense.pre+row];
                if(group==2&&std::abs(part?z.imag():z.real())<4*epsilon)smooth=false;
                if(group==3&&std::abs(z)<4*epsilon)smooth=false;
            }
            const unsigned at=2*(dense.weights+row*(dense.columns+1)+dense.columns)+part;
            if(smooth&&std::abs(average[at])>peak) {peak=std::abs(average[at]);selected=at;selected_row=row;}
        }
        require(begin<end&&peak>1.e-7,"Active custom group lacks a smooth, resolved Dense bias derivative");
        require(distribution.activation(selected_row)==Distribution::kinds[group],"Selected derivative row belongs to another activation");
        check(selected,names[group],selected_row);begin=end;
    }
    // A retained recurrent candidate bias tests the temporal backward path;
    // the real yaw bias anchors the normalization of the independent objective.
    unsigned selected=0,selected_row=0;double peak=0;
    for(unsigned row=3*ai::typed_width;row<4*ai::typed_width;++row)for(unsigned part=0;part<2;++part) {
        const unsigned at=2*(lstm.weights+row*(lstm.columns+1)+lstm.columns)+part;
        if(std::abs(average[at])>peak){peak=std::abs(average[at]);selected=at;selected_row=row;}
    }
    check(selected,"lstm-candidate",selected_row);
    check(2*(head.weights+head.columns),"yaw-head",0);
}
} // namespace

int main(int argc,char **argv) {try {
    std::cout.setf(std::ios::unitbuf);const auto started=Clock::now();
    std::string suite="all";unsigned selected_mask=0;
    for(int i=1;i<argc;++i) {
        const std::string argument=argv[i];require(i+1<argc,"Missing qualification option value");
        if(argument=="--suite")suite=argv[++i];
        else if(argument=="--mask") {
            const auto parsed=std::stoul(argv[++i]);
            require(parsed>=1&&parsed<=31,"--mask must be in1..31");selected_mask=static_cast<unsigned>(parsed);
        }
        else throw std::runtime_error("Unknown custom-count qualification option");
    }
    require(suite=="all"||suite=="canonical"||suite=="custom"||suite=="gradients","Unknown qualification suite");
    require(!selected_mask||(suite=="canonical"&&selected_mask<=31),"--mask requires canonical suite and mask1..31");
    std::vector<float> weights(ai::TypedDirectReducedLayout::real_parameters);
    ai::initialize_reduced_typed_weights(weights,776531U,31,true);
    require(ai::valid_reduced_typed_weights(weights,true),"Invalid matched qualification initializer");
    if(suite=="all"||suite=="canonical")for(unsigned mask=1;mask<=31;++mask) {
        if(selected_mask&&mask!=selected_mask)continue;
        forward_case(weights,Distribution::canonical_subset(768,mask),true);
    }
    if(suite=="all"||suite=="custom") {
        forward_case(weights,Distribution(768,{137,211,173,101,146}),false);
        forward_case(weights,Distribution(768,{257,0,191,0,320}),false);
        forward_case(weights,Distribution(768,{0,257,0,511,0}),false);
        for(unsigned group=0;group<5;++group) {
            Distribution::Counts counts{};counts[group]=768;
            forward_case(weights,Distribution(768,counts),false);
        }
    }
    if(suite=="all"||suite=="gradients")gradient_case(weights);
    std::cout<<"custom_count_qualification suite="<<suite<<" forward_cases="<<forward_cases<<" derivative_checks="<<gradient_checks
        <<" peak_reported_gpu_bytes="<<peak_gpu_bytes<<" host_weight_spans_max=3 elapsed_seconds="
        <<std::chrono::duration<double>(Clock::now()-started).count()<<" checks="<<checks<<" passed\n";
    return 0;
}catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
