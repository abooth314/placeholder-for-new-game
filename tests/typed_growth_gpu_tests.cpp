#include "app/typed_gpu.hpp"
#include "typed_gradient_reference.hpp"
#include "../tools/typed_lab_wait.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

// No World, assets, rendering, model directory or file writes. One test process
// occupies one coordinated NN slot. --suite forward|identity|freeze|boundary|all limits
// work; freeze owns two class optimizer banks in one GPU context. Root runs it.
namespace {
namespace ai=curved::combat_ai;
using Clock=std::chrono::steady_clock;
unsigned checks=0;
void require(bool value,const char *message){++checks;if(!value)throw std::runtime_error(message);}
template<class F>void wait_gpu(F poll){curved::activation_lab::PollWait pause(true);const auto end=Clock::now()+std::chrono::seconds(240);
    for(;;){const auto p=poll();if(p==ai::Poll::Ready)return;require(p==ai::Poll::Busy,"Growth GPU operation failed");require(Clock::now()<end,"Growth GPU operation timed out");pause.pause();}}
ai::AutonomousInput fixture(const ai::TypedGraph &g,unsigned role=1,unsigned t=0){ai::AutonomousInput in;in.model=role;auto &o=in.observation;
    o.self[ai::AutoHealth]=70;o.self[ai::AutoMaxHealth]=100;o.self[ai::AutoStamina]=60;o.self[ai::AutoMaxStamina]=100;
    o.self[ai::AutoYaw]=.37f+.02f*std::sin(float(t));o.self[ai::AutoPitch]=-.21f+.03f*std::cos(float(t));
    o.self[ai::AutoLookRateLimit]=4;o.typed.self.valid=1;o.trigger_mask=(1U<<ai::autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
    o.objects[0][ai::AutoPresent]=o.objects[0][ai::AutoFocusEligible]=o.objects[0][ai::AutoGoalEligible]=1;
    o.objects[0][ai::AutoForward]=8;o.objects[0][ai::AutoRight]=-3;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;o.typed.objects[0].identity=123;
    for(unsigned i=0;i<4*ai::typed_state_cells;++i)in.memory[i]=7;
    for(unsigned i=0;i<2*g.active_state_cells;++i){in.memory[i]=.03f*std::sin(float(i)*.17f);in.memory[2*ai::typed_state_cells+i]=.04f*std::cos(float(i)*.19f);}
    in.memory[4*ai::typed_state_cells]=.13f;in.memory[4*ai::typed_state_cells+1]=.77f;return in;}
float difference(const ai::AutonomousOutput &a,const ai::AutonomousOutput &b){float maximum=0;const auto scalar=[&](float x,float y){require(std::isfinite(x)&&std::isfinite(y),"Nonfinite growth output");if(x< -1.e20f&&y< -1.e20f)return;maximum=std::max(maximum,std::abs(x-y));};
    for(unsigned i=0;i<a.heads.size();++i){scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag());}
    for(unsigned i=0;i<ai::typed_requests;++i)scalar(a.request_logits[i],b.request_logits[i]);
    for(unsigned i=0;i<65;++i){scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]);}
    for(unsigned i=0;i<ai::typed_state_floats;++i)scalar(a.memory[i],b.memory[i]);
    for(unsigned i=0;i<2;++i){scalar(a.clock_periods[i],b.clock_periods[i]);scalar(a.clock_openness[i],b.clock_openness[i]);}return maximum;}
ai::TypedDenseDistributions distributions(const ai::TypedGraph &g){auto result=ai::typed_lab_dense_distributions(g);
    result[0]=ai::TypedActivationDistribution(768,{48,592,0,128,0});
    result[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{73,91,83,61,76});
    if(g.stage_count>=2)result[ai::typed_dense_matrix(g,2)]=ai::TypedActivationDistribution(512,{128,64,256,32,32});
    if(g.stage_count>=3)result[ai::typed_dense_matrix(g,3)]=ai::TypedActivationDistribution(512,{32,256,64,128,32});return result;}
std::unique_ptr<curved::TypedLabCompute> backend(const ai::TypedGraph &g,const ai::TypedDenseDistributions &d,bool training=false,unsigned mask=0){curved::TypedLabOptions options;options.dense_distributions=d;options.trainable_matrices=mask;options.capture_readout_features=true;options.aim_only=training;options.center_heads=training;
    std::string error;auto gpu=curved::make_typed_lab_gpu(error,training,g,options);if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);return gpu;}
ai::AutonomousOutput infer(ai::Compute &gpu,std::span<const float> weights,const ai::AutonomousInput &in,std::uint64_t revision=1){std::array<ai::AutonomousOutput,1> out;
    require(gpu.submit_autonomous_weights_inference(weights,revision,std::span(&in,1)),"Growth inference rejected");wait_gpu([&]{return gpu.read_autonomous_inference(out);});return out[0];}
void forward_checks(){for(unsigned stages=1;stages<=3;++stages){const auto &g=ai::typed_lab_graph(stages);const auto d=distributions(g);std::vector<float> weights(2*g.parameters);ai::initialize_typed_lab_weights(weights,776531U,g);
    auto gpu=backend(g,d);auto in=fixture(g);float maximum=0,nonlinear_difference=0;
    for(unsigned t=0;t<3;++t){auto next=fixture(g,1,t);next.memory=in.memory;const auto out=infer(*gpu,weights,next);
        std::vector<std::complex<float>> nodes(g.nodes);const auto cpu=ai::typed_lab_reference(weights,next,g,d,nodes);maximum=std::max(maximum,difference(out,cpu));require(maximum<3.e-4f,"Staged CPU/GPU recurrent output mismatch");
        std::array<float,2*ai::typed_width> features{};wait_gpu([&]{return gpu->read_autonomous_readout_features(features);});const auto &head=g.matrices[g.head_matrix];
        for(unsigned col=0;col<head.columns;++col){const auto z=nodes[head.input+col];require(std::abs(features[2*col]-z.real())<3.e-4f&&std::abs(features[2*col+1]-z.imag())<3.e-4f,"Captured Dense4 features differ from CPU head input");
            const auto h=g.stages[g.stage_count-1].hidden;nonlinear_difference=std::max(nonlinear_difference,std::abs(z-nodes[h+col]));}
        for(unsigned row=0;row<head.rows;++row){const unsigned at=2*(head.weights+row*(head.columns+1));double value=weights[at+2*head.columns];for(unsigned col=0;col<2*head.columns;++col)value+=double(weights[at+col])*features[col];
            const float actual=row<4?(row%2?out.heads[row/2].imag():out.heads[row/2].real()):row<head.rows-1?out.request_logits[row-4]:out.heads.back().real();require(std::abs(value-actual)<2.e-5,"Captured nonlinear features do not reconstruct GPU heads");}
        for(unsigned i=2*g.active_state_cells;i<2*ai::typed_state_cells;++i)require(out.memory[i]==0&&out.memory[2*ai::typed_state_cells+i]==0,"Inactive staged state was not zero");
        for(unsigned i=0;i<2;++i)require(out.clock_periods[i]==0&&out.clock_openness[i]==0&&out.memory[4*ai::typed_state_cells+i]==0,"Clockless staged graph exposed timing state");in.memory=out.memory;}
    require(nonlinear_difference>1.e-4f,"Nonlinear Dense4 fixture is indistinguishable from LSTM memory");std::cout<<"growth forward stages="<<stages<<" words="<<weights.size()<<" max_error="<<maximum<<" nonlinear_difference="<<nonlinear_difference<<'\n';}}
void identity_check(){const auto &g=ai::typed_lab_graph(1);auto d=distributions(g);d[g.final_dense_matrix]=ai::TypedActivationDistribution(384,{0,0,0,0,384});
    std::vector<float> source(ai::TypedDirectReducedLayout::real_parameters),grown(2*g.parameters);ai::initialize_reduced_typed_weights(source,776531U,11,true);ai::initialize_typed_lab_weights(grown,776531U,g);
    const unsigned core=2*g.matrices[g.final_dense_matrix].weights;std::copy_n(source.begin(),core,grown.begin());
    for(unsigned index:{g.head_matrix,g.pointer_matrix}){const auto &to=g.matrices[index],&from=ai::direct_reduced_typed_graph.matrices[index-1];std::copy_n(source.begin()+2*from.weights,2*to.rows*(to.columns+1),grown.begin()+2*to.weights);}
    const auto &dense=g.matrices[g.final_dense_matrix];std::fill_n(grown.begin()+2*dense.weights,2*dense.rows*(dense.columns+1),0.f);for(unsigned row=0;row<dense.rows;++row)grown[2*(dense.weights+row*(dense.columns+1)+row)]=1;
    require(std::equal(source.begin(),source.begin()+core,grown.begin()),"Identity growth changed retained core words");auto gpu=backend(g,d);auto in=fixture(g);float maximum=0;
    for(unsigned t=0;t<3;++t){auto next=fixture(g,1,t);next.memory=in.memory;const auto old=ai::reduced_typed_reference(source,next,11,{},true,false,ai::TypedInputView::Full,&*d[0]);const auto cpu=ai::typed_lab_reference(grown,next,g,d);require(difference(old,cpu)<1.e-6f,"Identity Dense4 changed direct CPU policy");
        const auto out=infer(*gpu,grown,next);maximum=std::max(maximum,difference(out,old));require(maximum<3.e-4f,"Identity growth GPU policy differs from retained direct reference");in.memory=out.memory;}
    std::cout<<"identity Dense4 CPU/GPU parity max="<<maximum<<'\n';}
std::array<curved::TypedLabMatrixState,5> states(curved::TypedLabCompute &gpu,unsigned role=1){std::array<curved::TypedLabMatrixState,5> result;for(unsigned i=0;i<result.size();++i)require(gpu.read_matrix_state(role,i,result[i]),"Optimizer state receipt unavailable");return result;}
void train(curved::TypedLabCompute &gpu,std::span<const float> weights,const ai::AutonomousSequence &seq,std::span<float> candidate,unsigned role,std::uint64_t revision){require(gpu.submit_autonomous_training(weights,seq,role,revision),"Growth training rejected");require(!gpu.set_trainable_matrices(role,0),"Busy backend accepted a freeze change");wait_gpu([&]{return gpu.read_autonomous_training(candidate);});require(ai::valid_typed_lab_weights(candidate,ai::typed_lab_graph(1)),"Invalid staged candidate weights");}
void freeze_checks(){const auto &g=ai::typed_lab_graph(1);const auto d=distributions(g);std::vector<float> weights(2*g.parameters),candidate(weights.size());ai::initialize_typed_lab_weights(weights,776531U,g);
    const auto &head=g.matrices[g.head_matrix];for(unsigned row=0;row<2;++row)for(unsigned col=0;col<head.columns;++col){const auto at=2*(head.weights+row*(head.columns+1)+col);weights[at]*=16;weights[at+1]*=16;}
    auto seq=std::make_unique<ai::AutonomousSequence>();seq->initial_memory=fixture(g).memory;for(unsigned t=0;t<ai::autonomous_burn_in+3;++t){auto &s=seq->steps[t];s.active=s.supervised=1;s.observation=fixture(g,1,t).observation;s.behavior.controls={.3f-.01f*float(t),-.1f+.005f*float(t),0,0};s.behavior.focus=s.behavior.goal=64;}
    auto gpu=backend(g,d,true,0);const auto initial_input=fixture(g);(void)infer(*gpu,weights,initial_input);const auto lazy=states(*gpu);
    train(*gpu,weights,*seq,candidate,1,1);require(candidate==weights,"All-frozen training changed coefficients");const auto initial=states(*gpu);require(initial==lazy,"Allocating fresh optimizer banks changed declared zero-state receipts");require(!gpu->set_trainable_matrices(1,12),"Uncommitted candidate accepted a freeze change");gpu->commit_autonomous_update(2);require(states(*gpu)==initial,"All-frozen accepted update changed optimizer state");
    require(gpu->set_trainable_matrices(1,12),"Downstream freeze mask rejected");std::uint64_t revision=2;
    for(unsigned update=0;update<2;++update){train(*gpu,weights,*seq,candidate,1,revision);gpu->commit_autonomous_update(++revision);weights.swap(candidate);}
    const auto downstream=states(*gpu);for(unsigned matrix:{0U,1U,4U})require(downstream[matrix]==initial[matrix],"Downstream training changed frozen weights/moments/EMA/features/counters");
    require(downstream[2].steps==2&&downstream[3].steps==2&&downstream[2].average_initialized&&downstream[3].average_initialized,"Trainable matrix clocks did not advance independently");
    require(downstream[2].weights_hash!=initial[2].weights_hash&&downstream[2].feature_mean_hash!=initial[2].feature_mean_hash,"Downstream fixture produced no parameter/feature update");
    train(*gpu,weights,*seq,candidate,1,revision);require(states(*gpu)==downstream,"Rejected candidate changed accepted optimizer state");require(gpu->discard_lab_update(),"Cannot discard unaccepted staged candidate");
    require(gpu->set_trainable_matrices(1,2),"LSTM unfreeze rejected");train(*gpu,weights,*seq,candidate,1,revision);gpu->commit_autonomous_update(++revision);weights.swap(candidate);
    const auto lstm=states(*gpu);require(lstm[1].steps==1&&lstm[1].average_initialized,"Newly unfrozen LSTM did not begin its own first step");for(unsigned matrix:{0U,2U,3U,4U})require(lstm[matrix]==downstream[matrix],"LSTM-only training altered another matrix's state");
    // candidate now holds the exact pre-LSTM parameter vector. The fresh role's
    // first LSTM update must match despite role1's downstream training history.
    require(gpu->set_trainable_matrices(2,2),"Independent class freeze mask rejected");std::vector<float> fresh(weights.size());train(*gpu,candidate,*seq,fresh,2,revision-1);gpu->commit_autonomous_update(revision);
    require(fresh==weights,"Frozen history aged newly unfrozen LSTM optimizer initialization");curved::TypedLabMatrixState fresh_lstm;require(gpu->read_matrix_state(2,1,fresh_lstm)&&fresh_lstm==lstm[1],"Independent first LSTM optimizer state differs");require(states(*gpu)==lstm,"Other class update changed role1 optimizer state");std::vector<float>().swap(fresh);
    require(gpu->set_trainable_matrices(1,12),"LSTM refreeze rejected");train(*gpu,weights,*seq,candidate,1,revision);gpu->commit_autonomous_update(++revision);weights.swap(candidate);require(states(*gpu)[1]==lstm[1],"Refrozen LSTM state changed");
    // Train Dense1 through frozen LSTM/Dense4/heads. This would fail if freeze
    // were implemented as the existing bow-only early backward return.
    require(gpu->set_trainable_matrices(1,1),"Earlier-layer trainability rejected");const auto before=states(*gpu);train(*gpu,weights,*seq,candidate,1,revision);gpu->commit_autonomous_update(++revision);const auto after=states(*gpu);for(unsigned matrix:{1U,2U,3U,4U})require(after[matrix]==before[matrix],"Gradient passage modified a frozen intermediate matrix");
    require(after[0].weights_hash!=before[0].weights_hash&&after[0].steps==1,"No backward gradient reached Dense1 through frozen intermediate matrices");
    std::vector<float> average(weights.size());require(gpu->read_autonomous_average(1,average),"Accepted Dense1 gradient unavailable");const auto &dense=g.matrices[0];unsigned selected=0;float peak=0;
    for(unsigned row=48;row<640;++row)for(unsigned part=0;part<2;++part){const auto at=2*(dense.weights+row*(dense.columns+1)+dense.columns)+part;if(std::abs(average[at])>peak){peak=std::abs(average[at]);selected=at;}}
    require(peak>1.e-7f,"Dense1 finite-difference fixture lacks a resolved SiLU path");auto detached=fixture(g);detached.memory=seq->initial_memory;for(unsigned t=0;t<ai::autonomous_burn_in;++t){detached.observation=seq->steps[t].observation;detached.memory=ai::typed_lab_reference(weights,detached,g,d).memory;}
    const float old=weights[selected],high=old+.001f,low=old-.001f;const auto loss=[&](float value){weights[selected]=value;return typed_test::loss(weights,*seq,detached,{}, {},ai::TypedActivation::Mixed,g,0,ai::TypedInputView::Full,true,false,1.,nullptr,&d);};
    const double plus=loss(high),minus=loss(low);weights[selected]=old;const double numerical=(plus-minus)/(double(high)-low);std::cout<<"frozen-intermediate Dense1 gradient GPU="<<average[selected]<<" FP64="<<numerical<<'\n';require(std::abs(numerical)>1.e-7&&std::abs(average[selected]-numerical)<1.e-7+.04*std::abs(numerical),"Frozen intermediate backward path differs from independent FP64 loss");
    std::cout<<"freeze all/downstream/unfreeze/re-freeze/reject/class-isolation/state-hash checks passed\n";
}
}
void typed_growth_boundary_gpu_tests();
void typed_growth_frozen_real_head_rows_gpu_tests();
void typed_growth_frozen_final_dense_tail_gpu_tests();
int main(int argc,char **argv){try{std::cout.setf(std::ios::unitbuf);std::string suite="all";if(argc>1){require(argc==3&&std::string(argv[1])=="--suite","Pass --suite forward|identity|freeze|boundary|all");suite=argv[2];}require(suite=="all"||suite=="forward"||suite=="identity"||suite=="freeze"||suite=="boundary","Unknown staged qualification suite");
    const auto started=Clock::now();if(suite=="all"||suite=="forward")forward_checks();if(suite=="all"||suite=="identity")identity_check();if(suite=="all"||suite=="freeze"){freeze_checks();typed_growth_frozen_real_head_rows_gpu_tests();typed_growth_frozen_final_dense_tail_gpu_tests();}if(suite=="all"||suite=="boundary")typed_growth_boundary_gpu_tests();
    std::cout<<"typed_growth_gpu_checks="<<checks<<" suite="<<suite<<" seconds="<<std::chrono::duration<double>(Clock::now()-started).count()<<" passed\n";return 0;
}catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
