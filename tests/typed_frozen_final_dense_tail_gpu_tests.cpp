// Staged laboratory tail-row qualification; no World/assets/model export.
#include "app/typed_gpu.hpp"
#include "app/typed_gpu_program.hpp"
#include "../tools/typed_lab_wait.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
namespace ai=curved::combat_ai;
namespace program=curved::typed_gpu_detail;
constexpr std::uint32_t look_rows=3U;
void need(bool value,const char *message){if(!value)throw std::runtime_error(message);}
template<class F>void wait_gpu(F poll){curved::activation_lab::PollWait pause(true);const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(240);
    for(;;){const auto state=poll();if(state==ai::Poll::Ready)return;need(state==ai::Poll::Busy&&std::chrono::steady_clock::now()<end,"Row-freeze GPU failed/timed out");pause.pause();}}
bool exact(std::span<const float> a,std::span<const float> b){return std::ranges::equal(std::as_bytes(a),std::as_bytes(b));}
ai::TypedDenseDistributions counts(const ai::TypedGraph &g){auto d=ai::typed_lab_dense_distributions(g);
    d[0]=ai::TypedActivationDistribution(768,{48,592,0,128,0});
    d[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{0,0,0,0,384});return d;}
ai::AutonomousInput input(){ai::AutonomousInput in;in.model=1;auto &o=in.observation;
    o.self[ai::AutoHealth]=o.self[ai::AutoMaxHealth]=100;o.self[ai::AutoLookRateLimit]=4;o.self[ai::AutoYaw]=.37f;o.self[ai::AutoPitch]=-.21f;
    o.typed.self.valid=1;o.trigger_mask=(1U<<ai::autonomous_triggers)-1U;o.weapon_mask=0xffffffffU;
    o.objects[0][ai::AutoPresent]=o.objects[0][ai::AutoFocusEligible]=o.objects[0][ai::AutoGoalEligible]=1;
    o.objects[0][ai::AutoForward]=8;o.objects[0][ai::AutoRight]=-3;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;o.typed.objects[0].identity=123;return in;}
std::unique_ptr<ai::AutonomousSequence> sequence(){auto result=std::make_unique<ai::AutonomousSequence>();const auto in=input();
    for(unsigned t=0;t<ai::autonomous_burn_in+3;++t){auto &s=result->steps[t];s.active=s.supervised=1;s.observation=in.observation;
        s.behavior.controls={.7f,-.4f,.6f,-.3f};s.behavior.focus=s.behavior.goal=ai::autonomous_none;s.behavior.goal_active=1;}
    return result;}
// Synthetic algebraic span fixture, not an admitted transformed source parent.
// D4 tail copies h0,h1; LOOK has exactly zero coefficients outside that tail.
std::vector<float> initial(const ai::TypedGraph &g){std::vector<float> w(2*g.parameters);ai::initialize_typed_lab_weights(w,776531U,g);
    const auto &dense=g.matrices[g.final_dense_matrix],&head=g.matrices[g.head_matrix];
    for(unsigned row=382;row<384;++row){
        const auto start=2*(dense.weights+row*(dense.columns+1));
        std::fill_n(w.begin()+start,2*(dense.columns+1),0.f);w[start+2*(row-382)]=1.f;
    }
    for(unsigned row=0;row<2;++row){
        const auto start=2*(head.weights+row*(head.columns+1));
        std::fill_n(w.begin()+start,2*(head.columns+1),0.f);
        w[start+2*(382+row)]=.8f;w[start+2*(382+row)+1]=.3f;
        w[start+2*head.columns]=row==0?.02f:-.03f;
    }
    need(ai::valid_typed_lab_weights(w,g),"Tail fixture bank invalid");return w;}
std::unique_ptr<curved::TypedLabCompute> backend(const ai::TypedGraph &g,unsigned tail,bool aim,bool centered,std::uint32_t matrices,
        const ai::TypedDenseDistributions &distribution){
    curved::TypedLabOptions o;o.dense_distributions=distribution;o.trainable_matrices=matrices;o.frozen_real_head_rows=look_rows;
    o.frozen_final_dense_tail_rows=tail;o.aim_only=aim;o.center_heads=centered;
    std::string error;auto gpu=curved::make_typed_lab_gpu(error,true,g,o);if(!gpu)throw std::runtime_error(error);
    gpu->configure_autonomous_training(false,true);return gpu;}
ai::AutonomousOutput infer(curved::TypedLabCompute &gpu,std::span<const float> weights,std::uint64_t revision){
    const auto in=input();ai::AutonomousOutput out;
    need(gpu.submit_autonomous_weights_inference(weights,revision,std::span(&in,1)),"Tail-freeze inference rejected");
    wait_gpu([&]{return gpu.read_autonomous_inference(std::span(&out,1));});return out;}
curved::TypedLabDenseTailState tail(curved::TypedLabCompute &gpu){curved::TypedLabDenseTailState state;
    need(gpu.read_final_dense_tail_state(1,state),"Accepted tail observer failed");
    need(state.first_row==382&&state.row_count==2&&state.weight_words==1540,"Unexpected tail state dimensions");return state;}
curved::TypedLabHeadRowsState rows(curved::TypedLabCompute &gpu,std::uint32_t mask){curved::TypedLabHeadRowsState s;
    need(gpu.read_real_head_rows_state(1,mask,s),"Accepted row-subset observer failed");return s;}
curved::TypedLabMatrixState matrix(curved::TypedLabCompute &gpu,unsigned m){curved::TypedLabMatrixState s;
    need(gpu.read_matrix_state(1,m,s),"Accepted matrix observer failed");return s;}
void update(curved::TypedLabCompute &gpu,std::vector<float> &weights,const ai::AutonomousSequence &seq,std::uint64_t &revision){std::vector<float> candidate(weights.size());
    need(gpu.submit_autonomous_training(weights,seq,1,revision),"Row-freeze update rejected");wait_gpu([&]{return gpu.read_autonomous_training(candidate);});
    const auto diag=gpu.autonomous_training_diagnostics();need(diag.valid&&diag.values[0]==0&&diag.values[16]>0&&diag.values[17]>0,"Expected nonzero pure supervised loss");
    need(ai::valid_typed_lab_weights(candidate,ai::typed_lab_graph(1)),"Row-freeze candidate invalid");gpu.commit_autonomous_update(++revision);weights.swap(candidate);}

void source_and_range_checks(){const auto &g=ai::typed_lab_graph(1);const auto d=counts(g);
    const auto source=[&](unsigned n){return program::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,false,true,false,1,nullptr,&d,true,look_rows,n);};
    const auto implicit=program::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,false,true,false,1,nullptr,&d,true,look_rows);
    need(implicit==source(0)&&implicit.find("LAB_FROZEN_FINAL_DENSE_TAIL")==std::string::npos,"Default0 shader text changed");
    bool nonlab_rejected=false;try{program::validate_final_dense_tail_freeze(g,&d,false,2);}catch(const std::invalid_argument&){nonlab_rejected=true;}need(nonlab_rejected,"Non-LAB source generation accepted tail freeze");
    const auto specialized=source(2);const std::string marker="LAB_FROZEN_FINAL_DENSE_TAIL";
    const auto a=specialized.find(marker),b=specialized.find(marker,a==std::string::npos?0:a+marker.size());
    need(a!=std::string::npos&&b!=std::string::npos&&specialized.find(marker,b+marker.size())==std::string::npos,"Expected exactly Update and bias-compensation tail guards");
    for(unsigned n:{1U,3U,384U}){bool rejected=false;try{(void)source(n);}catch(const std::invalid_argument&){rejected=true;}need(rejected,"Unsupported tail row count accepted");}
    std::string error;curved::TypedLabOptions o;o.frozen_final_dense_tail_rows=2;
    need(!curved::make_typed_gpu(error,false,{},ai::TypedClockMode::Learned,ai::TypedActivation::Mixed,o),"Production accepted LAB tail option");
    need(!curved::make_reduced_typed_gpu(error,false,31,{},true,false,o),"Reduced factory accepted LAB tail option");
    for(unsigned stage:{2U,3U}){const auto &other=ai::typed_lab_graph(stage);o.dense_distributions=ai::typed_lab_dense_distributions(other);
        need(!curved::make_typed_lab_gpu(error,false,other,o),"Other staged graph accepted narrow g1 tail freeze");}
    o.dense_distributions=d;(*o.dense_distributions)[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{383,0,0,0,1});
    need(!curved::make_typed_lab_gpu(error,false,g,o),"Nonlinear tail or fewer than two linear units accepted");
    o.frozen_final_dense_tail_rows=1;need(!curved::make_typed_lab_gpu(error,false,g,o),"Tail1 accepted by factory");
    o.frozen_final_dense_tail_rows=2;o.dense_distributions=d;auto malformed=g;++malformed.matrices[g.final_dense_matrix].weights;
    need(!curved::make_typed_lab_gpu(error,false,malformed,o),"Altered g1 descriptor accepted");
}
void default_zero_training_parity(){const auto &g=ai::typed_lab_graph(1);const auto source=initial(g);auto seq=sequence();
    struct Result{std::vector<float> weights;std::array<curved::TypedLabMatrixState,5> states;};
    const auto run=[&](bool explicit_zero){Result result;result.weights=source;curved::TypedLabOptions o;
        o.dense_distributions=counts(g);o.trainable_matrices=28;o.frozen_real_head_rows=look_rows;o.center_heads=true;
        if(explicit_zero)o.frozen_final_dense_tail_rows=0;
        std::string error;auto gpu=curved::make_typed_lab_gpu(error,true,g,o);if(!gpu)throw std::runtime_error(error);
        gpu->configure_autonomous_training(false,true);infer(*gpu,result.weights,1);std::uint64_t revision=1;
        for(unsigned n=0;n<2;++n)update(*gpu,result.weights,*seq,revision);
        for(unsigned index=0;index<g.matrix_count;++index)result.states[index]=matrix(*gpu,index);
        curved::TypedLabDenseTailState absent;need(!gpu->read_final_dense_tail_state(1,absent)&&gpu->frozen_final_dense_tail_rows()==0,"Default backend exposes a fictitious frozen tail");return result;};
    const auto implicit=run(false),zero=run(true);need(exact(implicit.weights,zero.weights)&&implicit.states==zero.states,"Default/explicit0 actual GPU coefficient or optimizer parity failed");
}
void fixed_look_while_other_features_learn(bool centered,bool nonlinear){const auto &g=ai::typed_lab_graph(1);auto d=counts(g);
    if(nonlinear)d[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{24,294,0,64,2});
    auto weights=initial(g);const auto before_weights=weights;auto seq=sequence();auto gpu=backend(g,2,false,centered,28,d);
    const auto before=infer(*gpu,weights,1);const auto d1_before=matrix(*gpu,0),l1_before=matrix(*gpu,1);const auto dense_before=matrix(*gpu,g.final_dense_matrix);const auto body_before=rows(*gpu,12);
    const auto tail_before=tail(*gpu);const auto look_before=rows(*gpu,look_rows);std::uint64_t revision=1;
    for(unsigned n=0;n<3;++n)update(*gpu,weights,*seq,revision);
    const auto after=infer(*gpu,weights,revision);
    need(matrix(*gpu,0)==d1_before&&matrix(*gpu,1)==l1_before,"Fixed D1/L1 state changed during mask28 test");
    need(tail(*gpu)==tail_before&&rows(*gpu,look_rows)==look_before,"Frozen tail/LOOK weight, moment or EMA bytes changed");
    need(std::as_bytes(std::span(&before.heads[0],1)).size()==std::as_bytes(std::span(&after.heads[0],1)).size()&&
        std::ranges::equal(std::as_bytes(std::span(&before.heads[0],1)),std::as_bytes(std::span(&after.heads[0],1))),"Fixed-input LOOK forward changed despite frozen isolated span");
    const auto dense_after=matrix(*gpu,g.final_dense_matrix);
    need(dense_after.weights_hash!=dense_before.weights_hash&&dense_after.first_moment_hash!=dense_before.first_moment_hash&&
        dense_after.second_moment_hash!=dense_before.second_moment_hash&&dense_after.gradient_average_hash!=dense_before.gradient_average_hash,
        "Active Dense4 prefix did not learn weights/m/v/EMA");
    need(rows(*gpu,12).weights_hash!=body_before.weights_hash,"Other real heads failed to learn");
    need(dense_after.steps==3&&gpu->frozen_final_dense_tail_rows()==2,"Shared matrix clock or immutable tail count differs");
    const auto &dense=g.matrices[g.final_dense_matrix];const auto start=2*(dense.weights+382*(dense.columns+1));
    need(exact(std::span(weights).subspan(start,1540),std::span(before_weights).subspan(start,1540)),"Actual tail coefficients/bias bytes changed");
    need(!exact(std::span(weights).subspan(2*dense.weights,2*382*(dense.columns+1)),std::span(before_weights).subspan(2*dense.weights,2*382*(dense.columns+1))),"Actual free-prefix coefficients unchanged");
    need(gpu->set_trainable_matrices(1,24)&&gpu->frozen_final_dense_tail_rows()==2,"Matrix phase change altered fixed tail option");
    update(*gpu,weights,*seq,revision);need(tail(*gpu)==tail_before,"Matrix phase change thawed tail");
}
void gradient_through_frozen_tail(){const auto &g=ai::typed_lab_graph(1);auto weights=initial(g);auto seq=sequence();
    auto gpu=backend(g,2,true,true,(1U<<g.stages[0].matrix)|(1U<<g.final_dense_matrix)|(1U<<g.head_matrix),counts(g));
    infer(*gpu,weights,1);const auto recurrent_before=matrix(*gpu,g.stages[0].matrix);const auto tail_before=tail(*gpu);const auto look_before=rows(*gpu,look_rows);
    std::uint64_t revision=1;for(unsigned n=0;n<2;++n)update(*gpu,weights,*seq,revision);
    need(tail(*gpu)==tail_before&&rows(*gpu,look_rows)==look_before,"Aim-only gradient test changed frozen state");
    need(matrix(*gpu,g.stages[0].matrix).weights_hash!=recurrent_before.weights_hash,"Nonzero LOOK loss failed to backprop through frozen LOOK and Dense4 tail into LSTM1");
}
}
void typed_growth_frozen_final_dense_tail_gpu_tests(){
    source_and_range_checks();default_zero_training_parity();
    fixed_look_while_other_features_learn(false,false);fixed_look_while_other_features_learn(true,false);fixed_look_while_other_features_learn(true,true);
    gradient_through_frozen_tail();
    std::cout<<"LAB final Dense4 tail: default0/range/frozen accepted-state/free-prefix learning/LOOK invariance/backprop passed\n";
}
