#include "app/typed_gpu.hpp"
#include "ai/combat_checkpoints.hpp"
#include "typed_gradient_reference.hpp"
#include <chrono>
#include <iostream>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool b,const char *s){if(!b)throw std::runtime_error(s);}
template<class F>void wait(F poll){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);
 for(;;){const auto p=poll();if(p==Poll::Ready)return;require(p==Poll::Busy,"Paired GPU operation failed");require(std::chrono::steady_clock::now()<deadline,"Paired GPU timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
AutonomousInput input(unsigned side){AutonomousInput in;auto &o=in.observation;in.model=side;
 o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;o.self[AutoYaw]=side?.4f:-.3f;o.self[AutoPitch]=side?.2f:-.25f;o.self[AutoLookRateLimit]=4;o.typed.self.valid=1;
 o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
 o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;o.objects[0][AutoForward]=8;o.objects[0][AutoRight]=side?3:-3;
 o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;o.typed.objects[0].identity=123+side;
 for(unsigned i=0;i<4*typed_state_cells;++i)in.memory[i]=.04f*std::sin(i*.17f+(side?1.f:0.f));
 in.memory[4*typed_state_cells]=side?.79f:.11f;in.memory[4*typed_state_cells+1]=side?.23f:.67f;return in;}
}
int main(){try{
 std::cout.setf(std::ios::unitbuf);std::string error;auto gpu=curved::make_typed_gpu(error,true);if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);
 const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);auto bank=std::make_unique<ModelWeights>(spec);initialize_model_weights(WeightSet::AutonomousTypedClocked,*bank,77331U);
 const auto &head=typed_graph.matrices[7];for(unsigned r=0;r<4;++r)for(unsigned c=0;c<head.columns;++c){const unsigned at=2*(head.weights+r*(head.columns+1)+c);(*bank)[0][at]*=16;(*bank)[0][at+1]*=16;}
 auto pair=std::make_unique<std::array<AutonomousSequence,2>>();
 for(unsigned s=0;s<2;++s){const auto fixture=input(s);(*pair)[s].initial_memory=fixture.memory;
  for(unsigned t=0;t<=32;++t){auto &step=(*pair)[s].steps[t];step.active=1;step.supervised=1;step.observation=fixture.observation;step.behavior.controls={s?.3f:-.25f,s?-.2f:.15f,.1f,-.1f};step.behavior.semantic_requests=s?1U<<AutoPrimary:0;step.behavior.focus=64;step.behavior.goal=64;}
 }
 const auto w=(*bank)[0];std::vector<float> candidate(w.size()),repeat(w.size()),average(w.size());
 require(!gpu->submit_autonomous_training_batch(w,{},0,1),"Empty paired batch accepted");
 (*pair)[0].steps[40].active=1;require(!gpu->submit_autonomous_training_batch(w,*pair,0,1),"Paired batch accepted active unused tail");(*pair)[0].steps[40].active=0;
 require(gpu->submit_autonomous_training_batch(w,*pair,0,1),"Paired training rejected");wait([&]{return gpu->read_autonomous_training(candidate);});require(valid_model_weights(candidate,spec),"Invalid paired candidate");
 const auto metrics=gpu->autonomous_training_diagnostics();require(metrics.valid&&metrics.values[AutoTrainDemonstrationSteps]==32,"Paired learning budget is not32");
 require(gpu->read_autonomous_average(0,average),"Unaccepted paired EMA unavailable");require(std::ranges::all_of(average,[](float v){return v==0;}),"Unaccepted pair modified persistent EMA");
 // Every node in the first sequence's unused tail is evaluated, but none may
 // seed sequence2 or contribute to pooled feature means/backpropagation.
 (*pair)[0].steps[48].observation.self[AutoYaw]=2.9f;
 require(gpu->submit_autonomous_training_batch(w,*pair,0,1),"Repeated pair rejected");wait([&]{return gpu->read_autonomous_training(repeat);});require(candidate==repeat,"Unused first-sequence tail leaked into second sequence");
 gpu->commit_autonomous_update(2);require(gpu->read_autonomous_average(0,average),"Accepted paired EMA unavailable");
 // Independent FP64 oracle: each sequence burns in from its own true h/c and
 // phases, then contributes16 rows. Centered directions use the pooled mean.
 std::array<AutonomousInput,2> detached;std::array<std::vector<typed_test::D>,2> means;
 for(unsigned s=0;s<2;++s){detached[s]=input(s);detached[s].memory=(*pair)[s].initial_memory;
  for(unsigned t=0;t<autonomous_burn_in;++t){detached[s].observation=(*pair)[s].steps[t].observation;detached[s].memory=typed_reference(w,detached[s]).memory;}
  means[s].resize(typed_graph.feature_mean_columns);auto oracle=std::make_unique<AutonomousSequence>((*pair)[s]);oracle->steps[32].active=0;typed_test::loss(w,*oracle,detached[s],means[s]);
 }
 const auto &lstm=typed_graph.matrices[1],&dense=typed_graph.matrices[6];const std::array probes{2*(dense.weights+300*(dense.columns+1)+13),2*(head.weights+head.columns),2*(lstm.weights+(3*typed_width+11)*(lstm.columns+1)+lstm.columns),2*typed_graph.clock_weights};
 for(unsigned index:probes){std::optional<std::pair<unsigned,typed_test::D>> centered;
  for(unsigned mi=0;mi<7;++mi){const auto &m=typed_graph.matrices[mi];if(index/2<m.weights||index/2>=m.weights+m.rows*(m.columns+1))continue;const unsigned row=(index/2-m.weights)/(m.columns+1),col=(index/2-m.weights)%(m.columns+1);
   if(col<m.columns){const auto mean=.5*(means[0][typed_graph.feature_mean_offsets[mi]+col]+means[1][typed_graph.feature_mean_offsets[mi]+col]);const bool real=m.kind==TypedMatrixKind::Lstm&&row<3*typed_width;centered=std::pair{m.weights+row*(m.columns+1)+m.columns,real?typed_test::D{index%2?mean.imag():mean.real(),0}:(index%2?typed_test::D{-mean.imag(),mean.real()}:mean)};}
  }
  const float old=w[index],epsilon=.005f,high=old+epsilon,low=old-epsilon;
  const auto loss=[&](float value){w[index]=value;double total=0;for(unsigned s=0;s<2;++s){auto seq=std::make_unique<AutonomousSequence>((*pair)[s]);seq->steps[32].active=0;auto shift=centered;if(shift)shift->second*=-(double(value)-old);total+=.5*typed_test::loss(w,*seq,detached[s],{},shift);}return total;};
  const double numerical=(loss(high)-loss(low))/(double(high)-low);w[index]=old;
  std::cout<<"Paired gradient "<<index<<" GPU="<<average[index]<<" FP64="<<numerical<<'\n';require(std::abs(average[index]-numerical)<1.e-9+.04*std::abs(numerical),"Pooled recurrent paired derivative mismatch");
 }
 // After capacity grew to2, singleton API and explicit singleton batch must
 // still see exactly their own replay/input row and uncommitted optimizer.
 auto singleton=std::make_unique<AutonomousSequence>((*pair)[0]);
 require(gpu->submit_autonomous_training(candidate,*singleton,0,2),"Singleton after paired allocation rejected");wait([&]{return gpu->read_autonomous_training(repeat);});
 require(gpu->submit_autonomous_training_batch(candidate,std::span(singleton.get(),1),0,2),"Explicit singleton batch rejected");wait([&]{return gpu->read_autonomous_training(candidate);});require(candidate==repeat,"Singleton and explicit singleton batch differ after capacity growth");
 // Use the same parameter bytes on another independent optimizer role. Its
 // first step must reproduce the first paired candidate despite role0 commit.
 require(gpu->submit_autonomous_training_batch(w,*pair,1,1),"Independent-class paired submission rejected");wait([&]{return gpu->read_autonomous_training(repeat);});
 gpu->commit_autonomous_update(2);std::vector<float> other(w.size());require(gpu->read_autonomous_average(1,other),"Independent-class paired EMA unavailable");require(average==other,"Paired optimizer state leaked between class roles");
 const auto compare_gradients=[&](std::span<const float> expected,std::span<const float> observed,const char *message){
  double squared_error=0,squared_reference=0;float maximum_error=0;
  for(unsigned at=0;at<expected.size();++at){const double difference=double(observed[at])-expected[at];squared_error+=difference*difference;squared_reference+=double(expected[at])*expected[at];maximum_error=std::max(maximum_error,float(std::abs(difference)));
   // Up to32 FP32 additions change order; allow small absolute noise near
   // cancellation and a relative allowance on resolved nonzero derivatives.
   require(std::abs(difference)<=2.e-7+2.e-4*std::abs(double(expected[at])),message);
  }
  std::cout<<message<<" max_abs="<<maximum_error<<" relative_L2="<<(squared_reference>0?std::sqrt(squared_error/squared_reference):0)<<'\n';
 };
 // Fresh role2 receives the identical weights and no optimizer history, but
 // shard order reverses. True initial states/phases travel with their shard.
 auto reordered=std::make_unique<std::array<AutonomousSequence,2>>();(*reordered)[0]=(*pair)[1];(*reordered)[1]=(*pair)[0];
 require(gpu->submit_autonomous_training_batch(w,*reordered,2,100),"Swapped-shard submission rejected");wait([&]{return gpu->read_autonomous_training(repeat);});gpu->commit_autonomous_update(101);
 require(gpu->read_autonomous_average(2,other),"Swapped-shard EMA unavailable");compare_gradients(average,other,"Swapped-shard pooled gradient mismatch");
 // Duplicating a16-row trajectory changes decision count but must not change
 // its normalized objective. Compare fresh roles3/4, including bootstrap32
 // active only in the paired representation, never a singleton loss row.
 (*reordered)[0]=(*pair)[0];(*reordered)[1]=(*pair)[0];
 require(gpu->submit_autonomous_training_batch(w,*reordered,3,200),"Duplicated-shard submission rejected");wait([&]{return gpu->read_autonomous_training(candidate);});
 require(gpu->autonomous_training_diagnostics().values[AutoTrainDemonstrationSteps]==32,"Duplicate pair did not report32 decisions");gpu->commit_autonomous_update(201);
 require(gpu->read_autonomous_average(3,average),"Duplicate-shard EMA unavailable");
 *singleton=(*pair)[0];for(unsigned t=32;t<autonomous_sequence_steps;++t)singleton->steps[t].active=0;
 require(gpu->submit_autonomous_training(w,*singleton,4,300),"Sixteen-row singleton submission rejected");wait([&]{return gpu->read_autonomous_training(repeat);});
 require(gpu->autonomous_training_diagnostics().values[AutoTrainDemonstrationSteps]==16,"Short singleton did not report16 decisions");gpu->commit_autonomous_update(301);
 require(gpu->read_autonomous_average(4,other),"Sixteen-row singleton EMA unavailable");compare_gradients(average,other,"Duplicate/singleton mean gradient mismatch");
 for(unsigned at=2*head.weights;at<2*(head.weights+head.rows*(head.columns+1));++at)
  require(std::abs(candidate[at]-repeat[at])<2.e-6f,"Duplicate/singleton head Adam update mismatch");
 std::cout<<"Paired independent trajectories, pooled numerical gradients, accepted-only state and singleton reuse passed\n";return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
