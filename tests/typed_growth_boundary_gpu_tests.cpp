#include "app/typed_gpu.hpp"
#include "../tools/typed_lab_wait.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Initially unlinked so the parent can freeze the old backend diagnostic exe.
// This helper has no main, World, assets, filesystem output, or model state.
// Root adds it to the coordinated existing GPU executable and invokes it.
namespace {
namespace ai=curved::combat_ai;
void boundary_require(bool value,const char *message) {
    if(!value)throw std::runtime_error(message);
}
template<class F>void boundary_wait(F poll) {
    curved::activation_lab::PollWait pause(true);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);
    for(;;) {
        const auto status=poll();if(status==ai::Poll::Ready)return;
        boundary_require(status==ai::Poll::Busy,"Boundary GPU operation failed");
        boundary_require(std::chrono::steady_clock::now()<deadline,"Boundary GPU operation timed out");pause.pause();
    }
}
using BoundaryState=std::array<curved::TypedLabMatrixState,5>;
BoundaryState boundary_state(curved::TypedLabCompute &gpu,unsigned role) {
    BoundaryState state;
    for(unsigned matrix=0;matrix<state.size();++matrix)
        boundary_require(gpu.read_matrix_state(role,matrix,state[matrix]),"Boundary accepted state unavailable");
    return state;
}
ai::AutonomousInput boundary_input(unsigned role) {
    ai::AutonomousInput input;input.model=role;auto &o=input.observation;
    o.self[ai::AutoHealth]=o.self[ai::AutoMaxHealth]=100;o.self[ai::AutoLookRateLimit]=4;
    o.typed.self.valid=1;o.trigger_mask=o.weapon_mask=0;
    o.objects[0][ai::AutoPresent]=o.objects[0][ai::AutoFocusEligible]=o.objects[0][ai::AutoGoalEligible]=1;
    o.objects[0][ai::AutoKind]=static_cast<float>(ai::AutonomousObjectKind::Actor);
    o.typed.objects[0].valid=o.typed.objects[0].state_known=o.typed.objects[0].actor=1;
    o.typed.objects[0].identity=931;
    return input;
}
void boundary_infer(curved::TypedLabCompute &gpu,std::span<const float> weights,unsigned role,std::uint64_t revision) {
    const auto input=boundary_input(role);ai::AutonomousOutput output;
    boundary_require(gpu.submit_autonomous_weights_inference(weights,revision,std::span(&input,1)),"Boundary inference rejected");
    boundary_wait([&]{return gpu.read_autonomous_inference(std::span(&output,1));});
}
std::unique_ptr<ai::AutonomousSequence> boundary_sequence(unsigned focus) {
    auto seq=std::make_unique<ai::AutonomousSequence>();const auto input=boundary_input(1);
    for(unsigned t=16;t<48;++t) {
        auto &step=seq->steps[t];step.active=step.supervised=1;step.observation=input.observation;
        step.behavior.focus=focus;step.behavior.goal=ai::autonomous_none;step.behavior.goal_active=0;
    }
    seq->steps[48].active=1;seq->steps[48].observation=input.observation;
    return seq;
}
void boundary_submit(curved::TypedLabCompute &gpu,std::span<const float> weights,const ai::AutonomousSequence &seq,
                     std::span<float> candidate,std::uint64_t revision) {
    boundary_require(gpu.submit_autonomous_training(weights,seq,1,revision),"Boundary training submission rejected");
    boundary_wait([&]{return gpu.read_autonomous_training(candidate);});
}
void projected_query_case(float bound) {
    const auto &graph=ai::typed_lab_graph(1);const auto &query=graph.matrices[graph.pointer_matrix];
    const auto &dense=graph.matrices[graph.final_dense_matrix];
    std::vector<float> weights(2*graph.parameters),candidate(weights.size());
    // The first object feature is the independently checked +1 present flag.
    // Two focus choices (this object and None) give an outward CE derivative
    // at +8 for target object and at -8 for target None.
    ai::TypedPacket packet;const auto input=boundary_input(1);ai::encode_typed_observation(input.observation,packet);
    boundary_require(packet[ai::typed_self_columns].real()==1&&packet[ai::typed_self_columns].imag()==0,"Present-feature premise differs");
    const unsigned coordinate=2*(query.weights+query.columns);
    const unsigned raw_bias=2*(dense.weights+dense.columns);
    weights[coordinate]=bound;weights[raw_bias]=9;
    boundary_require(ai::valid_typed_lab_weights(weights,graph),"Finite raw core bias9 incorrectly rejected");
    auto check_invalid=weights;check_invalid[2*(graph.matrices[graph.head_matrix].weights+graph.matrices[graph.head_matrix].columns)]=9;
    boundary_require(!ai::valid_typed_lab_weights(check_invalid,graph),"Finite non-core bias9 incorrectly admitted");
    std::vector<float>().swap(check_invalid);
    curved::TypedLabOptions options;options.dense_distributions=ai::typed_lab_dense_distributions(graph);
    (*options.dense_distributions)[graph.final_dense_matrix]=ai::TypedActivationDistribution(384,{0,0,0,0,384});
    options.trainable_matrices=1U<<graph.pointer_matrix;
    options.look_loss_weight=4;
    // Retain Grokfast and Adam. Decay0 makes the first sign reversal analytic
    // and bounded to two updates; projection itself is independent of decay.
    curved::TypedGradientFilter filter;filter.decay=0;filter.gain=2;
    std::string error;auto gpu=curved::make_typed_lab_gpu(error,true,graph,options,filter);
    if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);
    std::uint64_t revision=100;boundary_infer(*gpu,weights,1,revision);boundary_infer(*gpu,weights,2,revision);
    const auto initial=boundary_state(*gpu,1),other=boundary_state(*gpu,2);
    const unsigned outward=bound>0?0U:ai::autonomous_none;
    const unsigned inward=bound>0?ai::autonomous_none:0U;
    auto seq=boundary_sequence(outward);boundary_submit(*gpu,weights,*seq,candidate,revision);
    boundary_require(gpu->autonomous_training_diagnostics().valid,"Finite boundary update diagnostics invalid");
    boundary_require(ai::valid_typed_lab_weights(candidate,graph),"Outward projected candidate violates bounds");
    boundary_require(candidate[coordinate]==bound,"Outward query boundary step was not projected exactly");
    boundary_require(candidate[raw_bias]==9,"Frozen raw core bias9 was projected");
    boundary_require(boundary_state(*gpu,1)==initial,"Uncommitted boundary candidate changed accepted state");
    gpu->commit_autonomous_update(++revision);weights.swap(candidate);
    const auto outward_state=boundary_state(*gpu,1);
    for(unsigned matrix=0;matrix<graph.matrix_count;++matrix)if(matrix!=graph.pointer_matrix)
        boundary_require(outward_state[matrix]==initial[matrix],"Projection changed frozen weights/moments/EMA/means/counters");
    boundary_require(outward_state[graph.pointer_matrix].steps==1&&outward_state[graph.pointer_matrix].average_initialized,
                     "Projected query update did not preserve accepted optimizer initialization");
    boundary_require(boundary_state(*gpu,2)==other,"Projected update leaked into another class");
    seq=boundary_sequence(inward);boundary_submit(*gpu,weights,*seq,candidate,revision);
    boundary_require(ai::valid_typed_lab_weights(candidate,graph),"Inward candidate violates bounds");
    boundary_require(bound>0?candidate[coordinate]<bound:candidate[coordinate]>bound,"Inward Adam step stuck at projected boundary");
    gpu->commit_autonomous_update(++revision);weights.swap(candidate);
    const auto accepted=boundary_state(*gpu,1);
    seq=boundary_sequence(outward);boundary_submit(*gpu,weights,*seq,candidate,revision);
    boundary_require(boundary_state(*gpu,1)==accepted,"Discardable candidate changed accepted moments");
    boundary_require(gpu->discard_lab_update(),"Boundary candidate discard rejected");
    boundary_require(boundary_state(*gpu,1)==accepted&&boundary_state(*gpu,2)==other,"Discard changed accepted/class state");
    if(bound>0) {
        boundary_require(gpu->set_trainable_matrices(1,1U<<graph.final_dense_matrix),"Cannot select raw-bias nonfinite test");
        seq=boundary_sequence(0);
        // Corrupted incoming memory is rejected before any dispatch.
        seq->initial_memory[0]=std::numeric_limits<float>::quiet_NaN();
        seq->initial_memory[2*ai::typed_state_cells]=std::numeric_limits<float>::quiet_NaN();
        const auto before_invalid=boundary_state(*gpu,1);
        boundary_require(!gpu->submit_autonomous_training(weights,*seq,1,revision),"Nonfinite replay memory reached the GPU");
        boundary_require(boundary_state(*gpu,1)==before_invalid,"Invalid replay changed accepted optimizer state");
        // Also exercise the independent post-dispatch check. A finite but
        // extreme target overflows the weighted derivative in the shader.
        seq=boundary_sequence(0);
        seq->steps[ai::autonomous_burn_in].behavior.controls[0]=std::numeric_limits<float>::max();
        boundary_submit(*gpu,weights,*seq,candidate,revision);
        boundary_require(!std::isfinite(candidate[raw_bias]),"Nonfinite raw-bias proposal became a finite accepted sentinel");
        boundary_require(!ai::valid_typed_lab_weights(candidate,graph),"Nonfinite proposed bank passed validator");
        boundary_require(!gpu->autonomous_training_diagnostics().valid,"Nonfinite propagation did not invalidate loss diagnostics");
        bool rejected=false;try{gpu->commit_autonomous_update(revision+1);}catch(const std::logic_error &){rejected=true;}
        boundary_require(rejected,"Invalid candidate was committed");
        boundary_require(gpu->discard_lab_update(),"Cannot discard nonfinite boundary candidate");
        boundary_require(boundary_state(*gpu,1)==before_invalid&&boundary_state(*gpu,2)==other,
                         "Rejected nonfinite proposal altered accepted/frozen/class state");
    }
    std::cout<<"projected query boundary="<<bound<<" outward/inward/freeze/discard/class checks passed\n";
}
} // namespace

void typed_growth_boundary_gpu_tests() {
    projected_query_case(8);projected_query_case(-8);
}
