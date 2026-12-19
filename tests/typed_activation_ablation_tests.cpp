#include "app/typed_gpu.hpp"
#include "ai/combat_checkpoints.hpp"
#include "typed_gradient_reference.hpp"
#include <chrono>
#include <iostream>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool b,const char *s){if(!b)throw std::runtime_error(s);}
template<class F>void wait(F poll){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);for(;;){const auto p=poll();if(p==Poll::Ready)return;require(p==Poll::Busy,"Activation GPU operation failed");require(std::chrono::steady_clock::now()<deadline,"Activation GPU timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
float gain(TypedActivation a){return a==TypedActivation::CReLU?1.41421356f:a==TypedActivation::SplitSiLU?1.3f:a==TypedActivation::Cardioid?1.2f:a==TypedActivation::Linear?.7f:1.f;}
AutonomousInput fixture(){AutonomousInput in;auto &o=in.observation;o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;o.self[AutoYaw]=.37f;o.self[AutoPitch]=-.21f;o.self[AutoLookRateLimit]=4;o.typed.self.valid=1;
 o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;o.objects[0][AutoForward]=8;o.objects[0][AutoRight]=-3;
 o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;o.typed.objects[0].identity=123;
 for(unsigned i=0;i<4*typed_state_cells;++i)in.memory[i]=.02f*std::sin(i*.17f);in.memory[4*typed_state_cells]=.13f;in.memory[4*typed_state_cells+1]=.77f;return in;}
float difference(const AutonomousOutput &a,const AutonomousOutput &b){float maximum=0;const auto scalar=[&](float x,float y){require(std::isfinite(x)&&std::isfinite(y),"Nonfinite activation output");if(x< -1.e20f&&y< -1.e20f)return;maximum=std::max(maximum,std::abs(x-y));};
 for(unsigned i=0;i<a.heads.size();++i){scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag());}for(unsigned i=0;i<65;++i){scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]);}
 for(unsigned i=0;i<typed_requests;++i)scalar(a.request_logits[i],b.request_logits[i]);for(unsigned i=0;i<typed_state_floats;++i)scalar(a.memory[i],b.memory[i]);for(unsigned i=0;i<2;++i){scalar(a.clock_periods[i],b.clock_periods[i]);scalar(a.clock_openness[i],b.clock_openness[i]);}return maximum;}
}
int main(int argc,char **argv){try{
 require(argc==3&&std::string_view(argv[1])=="--activation","Pass --activation linear|radial|silu|crelu|cardioid|mixed");const std::string_view name=argv[2];
 const TypedActivation mode=name=="linear"?TypedActivation::Linear:name=="radial"?TypedActivation::RadialTanh:name=="silu"?TypedActivation::SplitSiLU:name=="crelu"?TypedActivation::CReLU:name=="cardioid"?TypedActivation::Cardioid:TypedActivation::Mixed;
 require(mode!=TypedActivation::Mixed||name=="mixed","Unknown activation");std::cout.setf(std::ios::unitbuf);
 const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);auto bank=std::make_unique<ModelWeights>(spec);auto w=(*bank)[0];std::vector<float> mixed(w.size());
 initialize_typed_weights(mixed,776531U);initialize_typed_weights(w,776531U,mode);
 for(const auto &m:typed_graph.matrices)for(unsigned row=0;row<m.rows;++row){const bool dense=m.kind==TypedMatrixKind::Mixed;
  const float ratio=dense?gain(typed_dense_activation(row,m.rows,mode))/gain(typed_activation_group(row,m.rows)):1;
  for(unsigned c=0;c<=m.columns;++c){const unsigned at=2*(m.weights+row*(m.columns+1)+c);for(unsigned component=0;component<2;++component){
   if(!dense||c==m.columns)require(w[at+component]==mixed[at+component],"Activation override changed nondense parameters or biases");
   else require(std::abs(w[at+component]-mixed[at+component]*ratio)<1.e-7f,"Activation initialization changed random draws or wrong gain");
  }}
 }
 require(w[2*typed_graph.clock_weights]==mixed[2*typed_graph.clock_weights]&&w[2*typed_graph.clock_weights+1]==mixed[2*typed_graph.clock_weights+1],"Dense activation override changed clocks");
 if(mode==TypedActivation::Mixed)require(std::equal(w.begin(),w.end(),mixed.begin()),"Default and explicit Mixed initialization differ");
 std::vector<float>().swap(mixed);
 // Make finite differences resolve the serial core without altering any
 // recurrent function. This is only a numerical qualification fixture.
 const auto &head=typed_graph.matrices[7];for(unsigned r=0;r<4;++r)for(unsigned c=0;c<head.columns;++c){const unsigned at=2*(head.weights+r*(head.columns+1)+c);w[at]*=16;w[at+1]*=16;}
 std::string error;auto gpu=curved::make_typed_gpu(error,true,{},TypedClockMode::Learned,mode);if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);
 auto in=fixture();std::array<AutonomousOutput,1> output;const std::array banks{ModelBank{nullptr,1,bank.get()}};float maximum=0;
 for(unsigned decision=0;decision<3;++decision){require(gpu->submit_autonomous_inference(banks,std::span(&in,1)),"Activation inference rejected");wait([&]{return gpu->read_autonomous_inference(output);});
  const auto reference=typed_reference(w,in,{},TypedClockMode::Learned,mode);maximum=std::max(maximum,difference(output[0],reference));require(maximum<3.e-4f,"Activation recurrent CPU/GPU mismatch");
  if(mode==TypedActivation::Mixed)require(difference(reference,typed_reference(w,in))==0,"Default and explicit Mixed reference differ");in.memory=output[0].memory;
 }
 std::cout<<name<<" recurrent maximum error="<<maximum<<'\n';
 auto seq=std::make_unique<AutonomousSequence>();seq->initial_memory=fixture().memory;
 for(unsigned t=0;t<autonomous_burn_in+3;++t){auto &step=seq->steps[t];step.active=1;step.supervised=1;step.observation=fixture().observation;step.behavior.controls={.3f,-.1f,.2f,-.15f};step.behavior.semantic_requests=1U<<AutoPrimary;step.behavior.focus=64;step.behavior.goal=64;}
 std::vector<float> candidate(w.size()),average(w.size());require(gpu->submit_autonomous_training(w,*seq,0,1),"Activation training rejected");wait([&]{return gpu->read_autonomous_training(candidate);});require(valid_model_weights(candidate,spec),"Invalid activation candidate");require(!std::equal(candidate.begin(),candidate.end(),w.begin()),"Activation training made no update");gpu->commit_autonomous_update(2);require(gpu->read_autonomous_average(0,average),"Activation EMA unavailable");
 auto detached=fixture();detached.memory=seq->initial_memory;for(unsigned t=0;t<autonomous_burn_in;++t){detached.observation=seq->steps[t].observation;detached.memory=typed_reference(w,detached,{},TypedClockMode::Learned,mode).memory;}
 std::vector<typed_test::D> means(typed_graph.feature_mean_columns);typed_test::loss(w,*seq,detached,means,{},mode);
 const auto &dense=typed_graph.matrices[6];unsigned selected=2*dense.weights;float peak=0;
 for(unsigned row=0;row<dense.rows;++row)for(unsigned c=0;c<dense.columns;++c)for(unsigned part=0;part<2;++part){const unsigned at=2*(dense.weights+row*(dense.columns+1)+c)+part;if(std::abs(average[at])>peak){peak=std::abs(average[at]);selected=at;}}
 require(peak>1.e-9f,"Dense derivative fixture has no resolved signal");
 const std::array probes{selected,2*(head.weights+head.columns)};
 for(unsigned index:probes){std::optional<std::pair<unsigned,typed_test::D>> centered;
  if(index/2>=dense.weights&&index/2<dense.weights+dense.rows*(dense.columns+1)){const unsigned row=(index/2-dense.weights)/(dense.columns+1),c=(index/2-dense.weights)%(dense.columns+1);const auto mean=means[typed_graph.feature_mean_offsets[6]+c];centered=std::pair{dense.weights+row*(dense.columns+1)+dense.columns,index%2?typed_test::D{-mean.imag(),mean.real()}:mean};}
  const float old=w[index],epsilon=.003f,hi=old+epsilon,lo=old-epsilon;
  const auto loss=[&](float value){w[index]=value;auto shift=centered;if(shift)shift->second*=-(double(value)-old);return typed_test::loss(w,*seq,detached,{},shift,mode);};
  const double plus=loss(hi),minus=loss(lo);w[index]=old;const double numerical=(plus-minus)/(double(hi)-lo);
  std::cout<<name<<" gradient "<<index<<" GPU="<<average[index]<<" FP64="<<numerical<<'\n';require(std::abs(average[index]-numerical)<1.e-9+.04*std::abs(numerical),"Activation centered derivative mismatch");
 }
 std::cout<<name<<" activation gain calibration, recurrence, training and FP64 derivatives passed\n";return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
