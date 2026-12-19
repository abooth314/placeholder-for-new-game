#include "app/typed_gpu.hpp"
#include "ai/combat_models.hpp"
#include "typed_gradient_reference.hpp"
#include "../tools/typed_activation_native_config.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool b,const char *s){if(!b)throw std::runtime_error(s);}
template<class F>void wait(F poll){const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(240);for(;;){const auto p=poll();if(p==Poll::Ready)return;require(p==Poll::Busy,"Reduced GPU operation failed");require(std::chrono::steady_clock::now()<until,"Reduced GPU timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
AutonomousInput fixture(){AutonomousInput in;in.model=1;auto &o=in.observation;o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;o.self[AutoYaw]=.37f;o.self[AutoPitch]=-.21f;o.self[AutoLookRateLimit]=4;o.typed.self.valid=1;
 o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;o.objects[0][AutoForward]=8;o.objects[0][AutoRight]=-3;
 o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;o.typed.objects[0].identity=123;
 // Active h/c use disjoint slabs in the full envelope. Poison unused cells
 // and phases so accidental contiguous-state or clock reads are observable.
 for(unsigned i=0;i<4*typed_state_cells;++i)in.memory[i]=7.f;
 for(unsigned i=0;i<2*typed_width;++i){in.memory[i]=.03f*std::sin(i*.17f);in.memory[2*typed_state_cells+i]=.04f*std::cos(i*.19f);}
 in.memory[4*typed_state_cells]=.13f;in.memory[4*typed_state_cells+1]=.77f;return in;}
float difference(const AutonomousOutput &a,const AutonomousOutput &b){float maximum=0;const auto scalar=[&](float x,float y){require(std::isfinite(x)&&std::isfinite(y),"Nonfinite reduced output");if(x< -1.e20f&&y< -1.e20f)return;maximum=std::max(maximum,std::abs(x-y));};
 for(unsigned i=0;i<a.heads.size();++i){scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag());}for(unsigned i=0;i<65;++i){scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]);}for(unsigned i=0;i<typed_requests;++i)scalar(a.request_logits[i],b.request_logits[i]);for(unsigned i=0;i<typed_state_floats;++i)scalar(a.memory[i],b.memory[i]);return maximum;}
void check_envelope(const AutonomousOutput &out){for(unsigned i=2*typed_width;i<2*typed_state_cells;++i){require(out.memory[i]==0,"Reduced hidden tail was not zero");require(out.memory[2*typed_state_cells+i]==0,"Reduced cell tail was not zero");}for(unsigned c=0;c<2;++c)require(out.memory[4*typed_state_cells+c]==0&&out.clock_periods[c]==0&&out.clock_openness[c]==0,"Reduced graph exposed clock state");}
}
int main(int argc,char **argv){try{
 std::cout.setf(std::ios::unitbuf);const unsigned mask=argc>=2?std::stoul(argv[1]):31;
 const bool lstm_only=argc>=3&&std::string_view(argv[2])=="--lstm-only";
 TypedInputView input_view=TypedInputView::Full;bool aim_only=false,center_heads=false,bow_only=false;for(int i=2;i<argc;++i){if(std::string_view(argv[i])=="--minimal-inputs")input_view=TypedInputView::ArcherMinimal;if(std::string_view(argv[i])=="--aim-only")aim_only=true;if(std::string_view(argv[i])=="--center-heads")center_heads=true;if(std::string_view(argv[i])=="--bow-only")bow_only=true;}
 float look_loss_weight=1;for(int i=2;i<argc;++i)if(std::string_view(argv[i])=="--look-loss-weight"){require(i+1<argc,"Missing look loss weight");look_loss_weight=std::stof(argv[++i]);}
 require(lstm_only?mask==0:mask>0&&mask<=31,"Pass mask1..31 for dense graphs or0 for LSTM-only");
 const bool direct=lstm_only||(argc>=3&&std::string_view(argv[2])=="--direct-lstm-output");const auto &graph=reduced_graph(direct,lstm_only);
 curved::activation_lab_native::validate_configuration(1,8,961331,2*graph.parameters,direct,lstm_only);
 bool bad_native=false;try{curved::activation_lab_native::validate_configuration(1,8,961331,2*graph.parameters,!direct);}catch(const std::invalid_argument&){bad_native=true;}require(bad_native,"Native evaluator accepted a different graph's bank size");
 const auto reference=[&](std::span<const float> w,const AutonomousInput &input){return reduced_typed_reference(w,input,mask,{},direct,lstm_only,input_view);};
 static_assert(!direct_reduced_typed_graph.has_final_dense&&direct_reduced_typed_graph.matrix_count==4&&direct_reduced_typed_graph.head_matrix==2&&direct_reduced_typed_graph.pointer_matrix==3);
 static_assert(direct_reduced_typed_graph.matrices[2].input==direct_reduced_typed_graph.stages[0].hidden&&direct_reduced_typed_graph.matrices[3].input==direct_reduced_typed_graph.stages[0].hidden);
 static_assert(TypedLayout::real_parameters==31348842);static_assert(reduced_typed_graph.stage_count==1&&reduced_typed_graph.matrix_count==5&&reduced_typed_graph.clock_count==0&&reduced_typed_graph.active_state_cells==384);
 static_assert(reduced_typed_graph.matrices[0].rows==768&&reduced_typed_graph.matrices[2].rows==384&&reduced_typed_graph.head_matrix==3&&reduced_typed_graph.pointer_matrix==4);
 for(unsigned width:{768U,384U})for(unsigned row=0;row<width;++row)require(typed_masked_activation_group(row,width,31)==typed_activation_group(row,width),"Full mask does not match legacy dense assignment");
 bool rejected=false;try{(void)typed_masked_activation_group(0,384,0);}catch(const std::invalid_argument &){rejected=true;}require(rejected,"Invalid empty mask accepted");
 std::vector<float> weights(2*graph.parameters),matched(weights.size());initialize_reduced_typed_weights(weights,776531U,mask,direct,lstm_only);initialize_reduced_typed_weights(matched,776531U,lstm_only?0U:31U,direct,lstm_only);require(weights==matched,"Reduced masks changed matched raw initialization");require(valid_reduced_typed_weights(weights,direct,lstm_only),"Invalid reduced initializer output");std::vector<float>().swap(matched);
 if(lstm_only){std::vector<float> original(TypedDirectReducedLayout::real_parameters);initialize_reduced_typed_weights(original,776531U,31,true);
  const auto &to=graph.matrices[0],&from=direct_reduced_typed_graph.matrices[1];
  for(unsigned row=0;row<to.rows;++row)require(std::equal(weights.begin()+2*(to.weights+row*(to.columns+1)+to.columns-typed_width),weights.begin()+2*(to.weights+(row+1)*(to.columns+1)),original.begin()+2*(from.weights+row*(from.columns+1)+from.columns-typed_width)),"LSTM-only changed recurrent coefficients or gate biases");
  for(unsigned i=1;i<3;++i){const auto &a=graph.matrices[i],&b=direct_reduced_typed_graph.matrices[i+1];require(std::equal(weights.begin()+2*a.weights,weights.begin()+2*(a.weights+a.rows*(a.columns+1)),original.begin()+2*b.weights),"LSTM-only changed retained output coefficients");}
 }else if(direct){std::vector<float> original(TypedReducedLayout::real_parameters);initialize_reduced_typed_weights(original,776531U,31);
  require(!valid_reduced_typed_weights(weights)&&!valid_reduced_typed_weights(original,true),"Different reduced layouts were accepted");
  for(unsigned i=0;i<graph.matrix_count;++i){const auto &to=graph.matrices[i],&from=reduced_typed_graph.matrices[i<2?i:i+1];require(std::equal(weights.begin()+2*to.weights,weights.begin()+2*(to.weights+to.rows*(to.columns+1)),original.begin()+2*from.weights),"Retained coefficients changed across architectures");}}
 auto in=fixture();auto clean=in;for(unsigned i=2*typed_width;i<2*typed_state_cells;++i){clean.memory[i]=0;clean.memory[2*typed_state_cells+i]=0;}clean.memory[4*typed_state_cells]=clean.memory[4*typed_state_cells+1]=0;
 require(difference(reference(weights,in),reference(weights,clean))==0,"Reduced CPU read unused memory or phases");
 rejected=false;try{(void)typed_reference(weights,in);}catch(const std::invalid_argument &){rejected=true;}require(rejected,"Full CPU accepted reduced-layout weights");
 std::string error;auto gpu=curved::make_reduced_typed_gpu(error,true,mask,{},direct,lstm_only,{input_view,aim_only,center_heads,bow_only,look_loss_weight});if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);
 require(!gpu->submit_autonomous_weights_inference(std::span(weights).first(weights.size()-2),1,std::span(&in,1)),"Reduced GPU accepted wrong weight layout");
 std::array<AutonomousInput,2> mixed_roles{in,in};mixed_roles[1].model=2;require(!gpu->submit_autonomous_weights_inference(weights,1,mixed_roles),"Raw single-class API accepted mixed roles");
 std::array<AutonomousOutput,1> output;float maximum=0;
 for(unsigned decision=0;decision<3;++decision){require(gpu->submit_autonomous_weights_inference(weights,1,std::span(&in,1)),"Reduced raw inference rejected");wait([&]{return gpu->read_autonomous_inference(output);});const auto cpu=reference(weights,in);maximum=std::max(maximum,difference(output[0],cpu));require(maximum<3.e-4f,"Reduced CPU/GPU recurrent mismatch");check_envelope(output[0]);in.memory=output[0].memory;}
 // A changed revision must upload the actual selected class span.
 const auto &head=graph.matrices[graph.head_matrix];const unsigned head_bias=2*(head.weights+head.columns);weights[head_bias]+=.125f;
 require(gpu->submit_autonomous_weights_inference(weights,2,std::span(&in,1)),"Reduced revision refresh rejected");wait([&]{return gpu->read_autonomous_inference(output);});require(difference(output[0],reference(weights,in))<3.e-4f,"Reduced raw revision remained stale");
 auto sequence=std::make_unique<AutonomousSequence>();sequence->initial_memory=fixture().memory;
 for(unsigned t=0;t<autonomous_burn_in+3;++t){auto &s=sequence->steps[t];s.active=1;s.supervised=1;s.observation=fixture().observation;s.behavior.controls={.3f,-.1f,.2f,-.15f};s.behavior.semantic_requests=1U<<AutoPrimary;s.behavior.focus=64;
  if(center_heads&&t>=autonomous_burn_in){const float pose=float(t-autonomous_burn_in)-1;s.observation.self[AutoPitch]=.5f*pose;s.observation.objects[0][AutoRight]=.4f*pose;s.behavior.controls[0]=pose*.6f+.2f;}}
 std::vector<float> candidate(weights.size()),average(weights.size());require(gpu->submit_autonomous_training(weights,*sequence,1,2),"Reduced training rejected");wait([&]{return gpu->read_autonomous_training(candidate);});require(valid_reduced_typed_weights(candidate,direct,lstm_only),"Invalid reduced training output");require(candidate!=weights,"Reduced optimizer made no update");require(gpu->read_autonomous_average(1,average),"Reduced unaccepted EMA unavailable");require(std::ranges::all_of(average,[](float g){return g==0;}),"Reduced candidate modified persistent EMA");gpu->commit_autonomous_update(3);require(gpu->read_autonomous_average(1,average),"Reduced accepted EMA unavailable");
 auto replay=fixture();replay.memory=sequence->initial_memory;double derivative=0;
 std::vector<std::complex<float>> head_nodes(graph.nodes);std::vector<std::complex<double>> head_mean(head.columns),head_raw_gradient(head.columns);
 for(unsigned t=0;t<autonomous_burn_in+3;++t){replay.observation=sequence->steps[t].observation;
  const auto out=center_heads?reduced_typed_reference(weights,replay,mask,head_nodes,direct,lstm_only,input_view):reference(weights,replay);replay.memory=out.memory;
  if(t>=autonomous_burn_in){const double e=look_loss_weight*(double(out.heads[0].real())-sequence->steps[t].behavior.controls[0]);if(!bow_only)derivative+=e/3;
   if(center_heads)for(unsigned col=0;col<head.columns;++col){const std::complex<double> x(head_nodes[head.input+col]);head_mean[col]+=x/3.;head_raw_gradient[col]+=e*x/3.;}}}
 require(std::abs(average[head_bias]-derivative)<1.e-6,"Reduced normalized head gradient mismatch");
 if(center_heads&&!bow_only){double maximum_error=0,mean_function_shift=double(candidate[head_bias])-weights[head_bias],largest=0;unsigned largest_col=0,largest_part=0;
  for(unsigned col=0;col<head.columns;++col){const auto expected=head_raw_gradient[col]-derivative*head_mean[col];const unsigned at=2*(head.weights+col);
   maximum_error=std::max({maximum_error,std::abs(double(average[at])-expected.real()),std::abs(double(average[at+1])-expected.imag())});
   mean_function_shift+=(double(candidate[at])-weights[at])*head_mean[col].real()+(double(candidate[at+1])-weights[at+1])*head_mean[col].imag();
   for(unsigned part=0;part<2;++part)if(std::abs(average[at+part])>largest){largest=std::abs(average[at+part]);largest_col=col;largest_part=part;}}
  const double expected_shift=-.0005*(3*derivative)/(std::abs(3*derivative)+1.e-8);
  require(maximum_error<1.e-6,"Centered real-head GPU gradient differs from independent feature covariance");
  require(std::abs(mean_function_shift-expected_shift)<2.e-6,"Centered head failed raw-bias coordinate compensation");
  auto detached=fixture();detached.memory=sequence->initial_memory;for(unsigned t=0;t<autonomous_burn_in;++t){detached.observation=sequence->steps[t].observation;detached.memory=reference(weights,detached).memory;}
  require(largest>1.e-7,"Centered head fixture has no contrast signal");const unsigned at=2*(head.weights+largest_col)+largest_part;const float old=weights[at],old_bias=weights[head_bias],high=old+.0001f,low=old-.0001f;
  const double feature=largest_part?head_mean[largest_col].imag():head_mean[largest_col].real();
  weights[at]=high;weights[head_bias]=float(old_bias-(double(high)-old)*feature);const double plus=typed_test::loss(weights,*sequence,detached,{}, {},TypedActivation::Mixed,graph,mask,input_view,aim_only,bow_only,look_loss_weight);
  weights[at]=low;weights[head_bias]=float(old_bias-(double(low)-old)*feature);const double minus=typed_test::loss(weights,*sequence,detached,{}, {},TypedActivation::Mixed,graph,mask,input_view,aim_only,bow_only,look_loss_weight);
  weights[at]=old;weights[head_bias]=old_bias;const double numerical=(plus-minus)/(double(high)-low);
  require(std::abs(average[at]-numerical)<2.e-5+.03*std::abs(numerical),"Centered real-head coordinate finite difference mismatch");
  std::cout<<"centered head max_covariance_error="<<maximum_error<<" mean_function_shift="<<mean_function_shift<<" expected="<<expected_shift<<" contrast_gradient="<<average[at]<<" finite_difference="<<numerical<<'\n';}
 if(aim_only){for(unsigned row=2;row<head.rows;++row){const auto at=2*(head.weights+row*(head.columns+1));require(std::equal(weights.begin()+at,weights.begin()+at+2*(head.columns+1),candidate.begin()+at),"Aim-only learning changed another head");}
  const auto &pointer=graph.matrices[graph.pointer_matrix];const auto at=2*pointer.weights;require(std::equal(weights.begin()+at,weights.begin()+at+2*pointer.rows*(pointer.columns+1),candidate.begin()+at),"Aim-only learning changed pointer weights");}
 if(bow_only){const unsigned frozen=2*(head.weights+4*(head.columns+1));
  require(hash_bytes(std::as_bytes(std::span<const float>(weights).first(frozen)))==hash_bytes(std::as_bytes(std::span<const float>(candidate).first(frozen))),"Bow-only update changed core/look/movement bits");
  require(std::ranges::all_of(std::span<const float>(average).first(frozen),[](float v){return v==0;}),"Bow-only update accumulated frozen parameter gradients");}
 if(direct){
  auto detached=fixture();detached.memory=sequence->initial_memory;
  for(unsigned t=0;t<autonomous_burn_in;++t){detached.observation=sequence->steps[t].observation;detached.memory=reference(weights,detached).memory;}
  const auto loss=[&](){return typed_test::loss(weights,*sequence,detached,{}, {},TypedActivation::Mixed,graph,mask,input_view,aim_only,bow_only,look_loss_weight);};
  // Bias derivatives need no feature-centering correction. Select a nonzero
  // path in each retained core and the pointer head; burn-in stays detached.
  const std::vector<unsigned> probe_matrices=bow_only?std::vector<unsigned>{graph.head_matrix,graph.pointer_matrix}:std::vector<unsigned>{0U,1U,aim_only?graph.head_matrix:graph.pointer_matrix};
  for(unsigned matrix:probe_matrices){const auto &m=graph.matrices[matrix];unsigned index=2*(m.weights+m.columns);
   for(unsigned row=0;row<m.rows;++row)for(unsigned part=0;part<2;++part){const unsigned at=2*(m.weights+row*(m.columns+1)+m.columns)+part;if(std::abs(average[at])>std::abs(average[index]))index=at;}
   require(std::abs(average[index])>1.e-7f,"Direct core/pointer received no gradient");const float old=weights[index],high=old+.0001f,low=old-.0001f;
   weights[index]=high;const double plus=loss();weights[index]=low;const double minus=loss();weights[index]=old;const double numerical=(plus-minus)/(double(high)-low);
   std::cout<<"direct matrix="<<matrix<<" gradient="<<average[index]<<" numerical="<<numerical<<'\n';require(std::abs(average[index]-numerical)<2.e-5+.03*std::abs(numerical),"Direct recurrent/pointer gradient mismatch");
  }
 }
 std::cout<<"Reduced direct="<<direct<<" lstm_only="<<lstm_only<<" mask="<<mask<<" words="<<weights.size()<<" max_recurrent_error="<<maximum<<" head_gradient="<<average[head_bias]<<" CPU="<<derivative<<" passed\n";return 0;
 }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
