// Staged laboratory GPU qualification; no World, assets or model export.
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
constexpr std::uint32_t look_rows=3U,all_rows=(1U<<ai::typed_head_rows)-1U;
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
std::vector<float> initial(const ai::TypedGraph &g){std::vector<float> w(2*g.parameters);ai::initialize_typed_lab_weights(w,776531U,g);
    const auto &head=g.matrices[g.head_matrix];
    for(unsigned row=0;row<2;++row)for(unsigned col=0;col<head.columns;++col){const auto at=2*(head.weights+row*(head.columns+1)+col);w[at]*=16;w[at+1]*=16;}
    need(ai::valid_typed_lab_weights(w,g),"Row-freeze fixture bank invalid");return w;}
std::unique_ptr<curved::TypedLabCompute> backend(const ai::TypedGraph &g,std::uint32_t frozen,bool aim,bool centered,std::uint32_t matrices){
    curved::TypedLabOptions o;o.dense_distributions=counts(g);o.trainable_matrices=matrices;o.frozen_real_head_rows=frozen;o.aim_only=aim;o.center_heads=centered;
    std::string error;auto gpu=curved::make_typed_lab_gpu(error,true,g,o);if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);return gpu;}
void infer(curved::TypedLabCompute &gpu,std::span<const float> weights){const auto in=input();ai::AutonomousOutput out;
    need(gpu.submit_autonomous_weights_inference(weights,1,std::span(&in,1)),"Row-freeze initial inference rejected");wait_gpu([&]{return gpu.read_autonomous_inference(std::span(&out,1));});}
curved::TypedLabHeadRowsState rows(curved::TypedLabCompute &gpu,std::uint32_t mask){curved::TypedLabHeadRowsState s;
    need(gpu.read_real_head_rows_state(1,mask,s),"Accepted row-subset observer failed");return s;}
curved::TypedLabMatrixState matrix(curved::TypedLabCompute &gpu,unsigned m){curved::TypedLabMatrixState s;
    need(gpu.read_matrix_state(1,m,s),"Accepted matrix observer failed");return s;}
void update(curved::TypedLabCompute &gpu,std::vector<float> &weights,const ai::AutonomousSequence &seq,std::uint64_t &revision){std::vector<float> candidate(weights.size());
    need(gpu.submit_autonomous_training(weights,seq,1,revision),"Row-freeze update rejected");wait_gpu([&]{return gpu.read_autonomous_training(candidate);});
    const auto diag=gpu.autonomous_training_diagnostics();need(diag.valid&&diag.values[0]==0&&diag.values[16]>0&&diag.values[17]>0,"Expected nonzero pure supervised loss");
    need(ai::valid_typed_lab_weights(candidate,ai::typed_lab_graph(1)),"Row-freeze candidate invalid");gpu.commit_autonomous_update(++revision);weights.swap(candidate);}

void source_and_range_checks(){const auto &g=ai::typed_lab_graph(1);const auto d=counts(g);
    const auto ordinary=program::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,true,true,false,1,nullptr,&d,true);
    const auto explicit_zero=program::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,true,true,false,1,nullptr,&d,true,0);
    need(ordinary==explicit_zero&&ordinary.find("LAB_FROZEN_REAL_HEAD_ROW")==std::string::npos,"Default0 shader source acquired row-freeze code");
    const auto specialized=program::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,g,0,true,true,false,1,nullptr,&d,true,look_rows);
    const std::string marker="LAB_FROZEN_REAL_HEAD_ROW";const auto a=specialized.find(marker),b=specialized.find(marker,a+marker.size());
    need(a!=std::string::npos&&b!=std::string::npos&&specialized.find(marker,b+marker.size())==std::string::npos,"Expected exactly optimizer and centered-bias guards");
    std::string error;curved::TypedLabOptions invalid;invalid.frozen_real_head_rows=1U<<ai::typed_head_rows;
    need(!curved::make_typed_lab_gpu(error,false,g,invalid),"Absent row bit accepted");
    invalid.frozen_real_head_rows=look_rows;
    need(!curved::make_typed_gpu(error,false,{},ai::TypedClockMode::Learned,ai::TypedActivation::Mixed,invalid),"Production factory accepted LAB row freeze");
    need(!curved::make_reduced_typed_gpu(error,false,31,{},true,false,invalid),"Reduced legacy factory accepted staged row freeze");}

void default_zero_training_parity(){const auto &g=ai::typed_lab_graph(1);const auto source=initial(g);auto seq=sequence();
    struct Result{std::vector<float> weights;std::array<curved::TypedLabMatrixState,5> states;};
    const auto run=[&](bool explicit_zero){Result result;result.weights=source;curved::TypedLabOptions o;
        o.dense_distributions=counts(g);o.trainable_matrices=(1U<<g.head_matrix)|(1U<<g.pointer_matrix);o.center_heads=true;
        if(explicit_zero)o.frozen_real_head_rows=0;
        std::string error;auto gpu=curved::make_typed_lab_gpu(error,true,g,o);if(!gpu)throw std::runtime_error(error);
        gpu->configure_autonomous_training(false,true);infer(*gpu,result.weights);std::uint64_t revision=1;
        for(unsigned n=0;n<2;++n)update(*gpu,result.weights,*seq,revision);
        for(unsigned matrix_index=0;matrix_index<g.matrix_count;++matrix_index)result.states[matrix_index]=matrix(*gpu,matrix_index);
        need(gpu->frozen_real_head_rows()==0,"Default row freeze mask is not zero");return result;};
    const auto implicit=run(false),explicit_zero=run(true);
    need(exact(implicit.weights,explicit_zero.weights)&&implicit.states==explicit_zero.states,"Default versus explicit0 changed actual GPU weights/optimizer state");}

void aim_gradient_passage(bool centered){const auto &g=ai::typed_lab_graph(1);auto weights=initial(g);const auto before_weights=weights;auto seq=sequence();
    auto gpu=backend(g,look_rows,true,centered,(1U<<g.final_dense_matrix)|(1U<<g.head_matrix));infer(*gpu,weights);
    const auto whole_head_before=rows(*gpu,all_rows),look_before=rows(*gpu,look_rows);const auto dense_before=matrix(*gpu,g.final_dense_matrix);
    curved::TypedLabHeadRowsState rejected;need(!gpu->read_real_head_rows_state(1,0,rejected)&&!gpu->read_real_head_rows_state(1,1U<<26,rejected),"Row observer accepted invalid subset");
    std::uint64_t revision=1;for(unsigned n=0;n<2;++n)update(*gpu,weights,*seq,revision);
    need(rows(*gpu,look_rows)==look_before,"Frozen look weight/m/v/EMA row bytes changed");
    need(rows(*gpu,all_rows)==whole_head_before,"Aim-only frozen look changed another head's zero-gradient weight/m/v/EMA");
    const auto dense_after=matrix(*gpu,g.final_dense_matrix);
    need(dense_after.weights_hash!=dense_before.weights_hash&&dense_after.steps==2,"Nonzero look gradient did not pass frozen head into Dense4");
    need(matrix(*gpu,g.head_matrix).steps==2,"Head matrix clock should remain shared, not per-row");
    need(gpu->frozen_real_head_rows()==look_rows,"Fixed row specialization changed");
    const auto &head=g.matrices[g.head_matrix];const auto at=2*head.weights,words=2*head.rows*(head.columns+1);
    need(exact(std::span(weights).subspan(at,words),std::span(before_weights).subspan(at,words)),"Actual full head coefficients/biases changed under aim-only freeze");}

void other_heads_active(){const auto &g=ai::typed_lab_graph(1);auto weights=initial(g);auto seq=sequence();
    auto gpu=backend(g,look_rows,false,true,1U<<g.head_matrix);infer(*gpu,weights);
    const auto look=rows(*gpu,look_rows),body=rows(*gpu,(1U<<2)|(1U<<3));std::uint64_t revision=1;
    for(unsigned n=0;n<2;++n)update(*gpu,weights,*seq,revision);
    need(rows(*gpu,look_rows)==look,"Other losses altered frozen look moments or coefficients");
    need(rows(*gpu,(1U<<2)|(1U<<3)).weights_hash!=body.weights_hash,"Other active real heads failed to update");
    need(gpu->set_trainable_matrices(1,(1U<<g.final_dense_matrix)|(1U<<g.head_matrix))&&gpu->frozen_real_head_rows()==look_rows,
         "Matrix phase change altered immutable row mask");
    update(*gpu,weights,*seq,revision);need(rows(*gpu,look_rows)==look,"Matrix phase change thawed fixed look rows");}
}

void typed_growth_frozen_real_head_rows_gpu_tests(){
    source_and_range_checks();default_zero_training_parity();aim_gradient_passage(false);aim_gradient_passage(true);other_heads_active();
    std::cout<<"LAB fixed real-head row masks: source/default0/range/gradient passage/row state/active other heads passed\n";
}
