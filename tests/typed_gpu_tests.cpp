#include "app/typed_gpu.hpp"
#include "app/typed_gpu_program.hpp"
#include "ai/typed_policy.hpp"
#include "ai/combat_checkpoints.hpp"
#include "typed_gradient_reference.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <fstream>
#include <limits>
#include <memory>
#include <thread>

using namespace curved::combat_ai;
namespace {
void require(bool value,const char *message) { if(!value) throw std::runtime_error(message); }
void output_layout() {
    namespace program=curved::typed_gpu_detail;
    std::vector<float> values(program::output_floats);
    for(unsigned i=0;i<values.size();++i)values[i]=float(i);
    const auto out=program::unpack_output(values);
    require(out.typed_clocked && out.heads[0]==std::complex<float>{0,1} &&
            out.heads[1]==std::complex<float>{2,3} && out.heads.back()==std::complex<float>{25,0},
            "Look, movement or value overlaps another output");
    for(unsigned i=0;i<typed_requests;++i)require(out.request_logits[i]==4+i,"GPU request order shifted");
    for(unsigned i=0;i<=autonomous_none;++i)
        require(out.focus_logits[i]==26+i && out.goal_logits[i]==91+i,"GPU focus/goal pointer order shifted");
    for(unsigned i=0;i<out.memory.size();++i)require(out.memory[i]==156+i,"GPU recurrent output order shifted");
    for(unsigned i=0;i<2;++i)require(out.clock_periods[i]==156+typed_state_floats+i &&
            out.clock_openness[i]==158+typed_state_floats+i,"GPU clock output order shifted");
    bool rejected=false;
    try {(void)program::unpack_output(std::span(values).subspan(1));} catch(const std::invalid_argument&){rejected=true;}
    require(rejected,"Truncated GPU output reached the decoder");
}
template<class Poller> void wait(Poller poll,Poll expected=Poll::Ready) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);
    for(;;) {
        const auto result=poll();if(result==expected) return;
        require(result==Poll::Busy,"Typed GPU operation failed");
        require(std::chrono::steady_clock::now()<deadline,"Typed GPU operation timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
float deviation(const AutonomousOutput &a,const AutonomousOutput &b) {
    float error=0;const auto scalar=[&](float x,float y) {
        require(std::isfinite(x) && std::isfinite(y),"Typed GPU/reference output contains a nonfinite value");
        if(x<-1.e20f && y<-1.e20f) return;error=std::max(error,std::abs(x-y));
    };
    for(unsigned i=0;i<a.heads.size();++i) { scalar(a.heads[i].real(),b.heads[i].real());scalar(a.heads[i].imag(),b.heads[i].imag()); }
    for(unsigned i=0;i<65;++i) { scalar(a.focus_logits[i],b.focus_logits[i]);scalar(a.goal_logits[i],b.goal_logits[i]); }
    for(unsigned i=0;i<typed_requests;++i) scalar(a.request_logits[i],b.request_logits[i]);
    for(unsigned i=0;i<typed_state_floats;++i) scalar(a.memory[i],b.memory[i]);
    for(unsigned i=0;i<2;++i) { scalar(a.clock_periods[i],b.clock_periods[i]);scalar(a.clock_openness[i],b.clock_openness[i]); }
    require(std::isfinite(error),"Typed GPU/reference difference is not finite");return error;
}
AutonomousInput fixture(unsigned role) {
    AutonomousInput input;input.model=role;auto &o=input.observation;
    o.self[AutoHealth]=70;o.self[AutoMaxHealth]=100;o.self[AutoStamina]=60;o.self[AutoMaxStamina]=100;
    o.self[AutoYaw]=.37f;o.self[AutoPitch]=-.21f;o.self[AutoLookRateLimit]=4.f;o.typed.self.valid=1;
    o.trigger_mask=(1U<<autonomous_triggers)-1;o.weapon_mask=0xffffffffU;
    o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=o.objects[0][AutoGoalEligible]=1;
    o.objects[0][AutoForward]=8;o.objects[0][AutoRight]=-3;
    o.typed.objects[0].valid=o.typed.objects[0].direction_known=o.typed.objects[0].state_known=1;
    o.typed.objects[0].identity=(1ULL<<55)+123;
    for(unsigned i=0;i<4*typed_state_cells;++i) input.memory[i]=.01f*std::sin(i*.17f);
    // Long lessons can accumulate finite cells well beyond a combat round's
    // length. Radial tanh must remain finite, including its large-radius tail.
    input.memory[2*typed_state_cells]=160.f;
    input.memory[4*typed_state_cells]=.13f;input.memory[4*typed_state_cells+1]=.27f;return input;
}
double supervised_loss(std::span<const float> weights,const AutonomousSequence &sequence,AutonomousInput input) {
    return typed_test::loss(weights,sequence,input);
}
}
void typed_policy_loss_gpu_tests();
int main(int argc,char **argv) {
    try {
        std::cout.setf(std::ios::unitbuf);std::cerr.setf(std::ios::unitbuf);
        output_layout();
        // The frozen growth qualification invokes this executable without flags.
        const bool loss_only=argc==2 && std::string_view(argv[1])=="--policy-loss";
        if(argc==1 || loss_only) typed_policy_loss_gpu_tests();
        if(loss_only) return 0;
        std::cout<<"Creating typed DirectCompute backend\n";
        const bool fast=argc>1 && std::string_view(argv[1])=="--fast-gradients";
        curved::TypedGradientFilter filter;
        if(fast) filter.component=curved::TypedGradientComponent::FastResidual;
        std::string error;auto gpu=curved::make_typed_gpu(error,true,filter);if(!gpu) throw std::runtime_error(error);
        gpu->configure_autonomous_training(false,true);
        std::cout<<gpu->device()<<"\n"<<"FP32 parameters per class "<<TypedLayout::real_parameters<<"\n";
        const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);auto bank=std::make_unique<ModelWeights>(spec);
        std::cout<<"Initializing seven independent class networks\n";
        initialize_model_weights(WeightSet::AutonomousTypedClocked,*bank,776531U);
        // Amplify this qualification fixture's readout sensitivity so numerical
        // derivatives can resolve the clock paths at FP32 precision.
        const auto &controlHead=typed_graph.matrices[7];
        for(unsigned row=0;row<4;++row) for(unsigned col=0;col<controlHead.columns;++col) {
            const auto at=2*(controlHead.weights+row*(controlHead.columns+1)+col);
            (*bank)[0][at]*=16;(*bank)[0][at+1]*=16;
        }
        std::array<std::uint64_t,classes> hashes{};
        for(unsigned i=0;i<classes;++i) {
            hashes[i]=hash_bytes(std::as_bytes((*bank)[i]));
            for(unsigned j=0;j<i;++j) require(hashes[i]!=hashes[j],"Class networks did not initialize independently");
        }
        std::cout<<"Checking typed GPU inference\n";
        std::array inputs{fixture(1),fixture(0)};std::array<AutonomousOutput,2> output;
        const std::array banks{ModelBank{nullptr,1,bank.get()}};
        require(gpu->submit_autonomous_inference(banks,inputs),"Typed inference submission failed");
        wait([&]{return gpu->read_autonomous_inference(output);});
        float maximum=0;
        for(unsigned i=0;i<inputs.size();++i) maximum=std::max(maximum,deviation(output[i],typed_reference((*bank)[inputs[i].model],inputs[i])));
        std::cout<<"CPU/GPU maximum difference "<<maximum<<"\n";require(maximum<3.e-4f,"Typed CPU/GPU forward mismatch");
        for(unsigned i=0;i<inputs.size();++i) inputs[i].memory=output[i].memory;
        require(gpu->submit_autonomous_inference(banks,inputs),"Typed recurrent inference failed");wait([&]{return gpu->read_autonomous_inference(output);});
        for(unsigned i=0;i<inputs.size();++i) require(deviation(output[i],typed_reference((*bank)[inputs[i].model],inputs[i]))<3.e-4f,"Typed recurrent CPU/GPU mismatch");
        if(argc>1 && std::string_view(argv[1])=="--inference-only") return 0;
        std::vector<AutonomousInput> all_inputs;for(unsigned role=0;role<classes;++role) all_inputs.push_back(fixture(role));
        std::vector<AutonomousOutput> all_outputs(classes);
        require(gpu->submit_autonomous_inference(banks,all_inputs),"All-class inference failed");
        wait([&]{return gpu->read_autonomous_inference(all_outputs);});
        auto sequence=std::make_unique<AutonomousSequence>();sequence->initial_memory=inputs[1].memory;
        for(unsigned t=0;t<=autonomous_burn_in+2;++t) {
            auto &step=sequence->steps[t];step.active=1;step.observation=inputs[1].observation;
            step.supervised=t>=autonomous_burn_in;step.behavior.controls={.3f,-.1f,.2f,-.15f};
            step.behavior.semantic_requests=(1U<<AutoPrimary)|(1U<<16);step.behavior.focus=64;step.behavior.goal=64;
        }
        std::vector<float> candidate(TypedLayout::real_parameters),average(TypedLayout::real_parameters);
        auto &learn=sequence->steps[autonomous_burn_in];
        const auto reject=[&](const char *message) {
            require(!gpu->submit_autonomous_training((*bank)[0],*sequence,0,1),message);
        };
        learn.behavior.focus=1;reject("GPU accepted masked focus label");learn.behavior.focus=autonomous_none;
        learn.behavior.goal=65;learn.behavior.goal_active=1;reject("GPU accepted out-of-range goal");
        learn.behavior.goal=autonomous_none;learn.behavior.goal_active=0;
        const auto saved_mask=learn.observation.trigger_mask;
        learn.observation.trigger_mask=0;reject("GPU accepted unavailable positive label");learn.observation.trigger_mask=saved_mask;
        const auto saved_memory=sequence->initial_memory[0];
        sequence->initial_memory[0]=std::numeric_limits<float>::infinity();reject("GPU accepted nonfinite replay memory");
        sequence->initial_memory[0]=saved_memory;
        const auto saved_yaw=learn.observation.self[AutoYaw];
        learn.observation.self[AutoYaw]=std::numeric_limits<float>::quiet_NaN();reject("GPU accepted nonfinite replay yaw");
        learn.observation.self[AutoYaw]=saved_yaw;
        auto bad=inputs[0];bad.memory.back()=std::numeric_limits<float>::quiet_NaN();
        require(!gpu->submit_autonomous_inference(banks,std::span(&bad,1)),"GPU accepted nonfinite inference clock");
        {
            // Poison only the second row. Even the good row must remain unpublished.
            const auto &m=typed_graph.matrices[typed_graph.head_matrix];
            auto &bias=(*bank)[0][2*(m.weights+m.columns)];
            const float saved=bias;
            bias=std::numeric_limits<float>::quiet_NaN();
            const std::array poisoned{ModelBank{nullptr,91,bank.get()}};
            output[0].heads[0]={301,401};output[1].heads[0]={302,402};
            require(gpu->submit_autonomous_inference(poisoned,inputs),"Poisoned batch fixture failed to submit");
            wait([&]{return gpu->read_autonomous_inference(output);},Poll::Failed);
            require(output[0].heads[0].real()==301 && output[1].heads[0].real()==302,
                    "A partially valid GPU batch was published");
            bias=saved;
            require(gpu->submit_autonomous_inference(banks,inputs),"Valid inference after a failed GPU read was blocked");
            wait([&]{return gpu->read_autonomous_inference(output);});
            for(unsigned i=0;i<inputs.size();++i) require(deviation(output[i],typed_reference((*bank)[inputs[i].model],inputs[i]))<3.e-4f,
                    "Retry after invalid GPU read lost its source bank");
            std::cout<<"Nonfinite two-row inference failed atomically and recovered\n";
        }
        // A laboratory selector and the online bank may use the same role
        // and revision number. Neither owns the other's coefficient storage.
        const auto first_input=std::span(all_inputs).first(1);
        const auto one=std::span(output).first(1);
        require(gpu->submit_autonomous_weights_inference((*bank)[1],1,first_input),"Raw selector submission failed");
        wait([&]{return gpu->read_autonomous_inference(one);});
        const auto other=output[0];
        require(deviation(other,all_outputs[0])>.001f,"Bank isolation fixture lacks contrast");
        require(gpu->submit_autonomous_weights_inference((*bank)[0],1,first_input),"Raw bank switch failed");
        wait([&]{return gpu->read_autonomous_inference(one);});
        const bool raw_ok=deviation(output[0],all_outputs[0])==0;
        require(gpu->submit_autonomous_weights_inference((*bank)[1],1,first_input),"Second raw selector submission failed");
        wait([&]{return gpu->read_autonomous_inference(one);});
        require(deviation(output[0],other)==0,"Second raw selector mismatch");
        std::cout<<"Checking recurrent typed GPU training\n";
        require(gpu->submit_autonomous_training((*bank)[0],*sequence,0,1),"Typed training submission failed");
        wait([&]{return gpu->read_autonomous_training(candidate);});
        require(gpu->read_autonomous_weights(0,average),"Training source bank read failed");
        const bool training_ok=hash_bytes(std::as_bytes(std::span(average)))==hashes[0];
        std::cout<<"Same revision, different source: raw inference "<<raw_ok<<", training "<<training_ok<<"\n";
        require(raw_ok && training_ok,"Stale weights at a same-revision bank switch");
        require(valid_model_weights(candidate,spec),"Typed training produced invalid weights");
        require(hash_bytes(std::as_bytes(std::span(candidate)))!=hashes[0],"Typed training did not change weights");
        const auto diagnostics=gpu->autonomous_training_diagnostics();
        require(diagnostics.valid && diagnostics.values[AutoTrainDemonstrationSteps]==3,"Typed supervised replay diagnostics invalid");
        require(gpu->read_autonomous_average(0,average),"Typed initial average readback failed");
        require(std::ranges::all_of(average,[](float v){return v==0;}),"Unaccepted update changed persistent Grokfast averages");
        gpu->commit_autonomous_update(2);
        require(gpu->read_autonomous_average(0,average),"Typed accepted average readback failed");
        require(std::ranges::any_of(average,[](float v){return v!=0;}),"Typed Grokfast averages did not commit");
        const auto &head=typed_graph.matrices[7];
        const unsigned primary_bias=2*(head.weights+(4+AutoPrimary)*(head.columns+1)+head.columns);
        const double filtered=(fast?1.:3.)*average[primary_bias];
        const double expected=(*bank)[0][primary_bias]-.0005*filtered/(std::abs(filtered)+1.e-8);
        require(std::abs(candidate[primary_bias]-expected)<5.e-7,"Typed Adam first step lacks moment bias correction");
        const unsigned value_begin=2*(head.weights+(typed_head_rows-1)*(head.columns+1));
        require(std::equal(candidate.begin()+value_begin,candidate.begin()+value_begin+2*(head.columns+1),(*bank)[0].begin()+value_begin),"Supervised replay trained the value head");
        std::vector<float> resident(TypedLayout::real_parameters);
        for(unsigned role=1;role<classes;++role) {
            require(gpu->read_autonomous_weights(role,resident),"Typed neighboring class readback failed");
            require(hash_bytes(std::as_bytes(std::span(resident)))==hashes[role],"A class update modified another class");
        }
        auto detached=fixture(0);detached.memory=sequence->initial_memory;
        for(unsigned t=0;t<autonomous_burn_in;++t) {
            detached.observation=sequence->steps[t].observation;detached.memory=typed_reference((*bank)[0],detached).memory;
        }
        const auto &lastDense=typed_graph.matrices[6];
        std::vector<typed_test::D> feature_means(typed_graph.feature_mean_columns);
        typed_test::loss((*bank)[0],*sequence,detached,feature_means);
        const auto &firstDense=typed_graph.matrices[0],&firstLstm=typed_graph.matrices[1],&middleLstm=typed_graph.matrices[3];
        const auto &schema=typed_feature_schema();
        const unsigned grounded=std::ranges::find(schema,std::string("self.grounded"),&TypedFeature::name)-schema.begin();
        const std::array probes{
            2*(controlHead.weights+(4+AutoPrimary)*(controlHead.columns+1)+controlHead.columns),
            2*(lastDense.weights+300*(lastDense.columns+1)+13),
            2*(firstDense.weights+11*(firstDense.columns+1)+grounded),
            2*(firstLstm.weights+(3*typed_width+11)*(firstLstm.columns+1)+firstLstm.columns),
            2*(middleLstm.weights+11*(middleLstm.columns+1)+13),
            2*typed_graph.clock_weights,2*typed_graph.clock_weights+1};
        for(unsigned index:probes) {
            auto weights=(*bank)[0];const float old=weights[index],epsilon=.005f;
            const float high=old+epsilon,low=old-epsilon;
            std::optional<std::pair<unsigned,typed_test::D>> direction;
            for(unsigned mi=0;mi<typed_graph.matrices.size();++mi) {
                const auto &m=typed_graph.matrices[mi];const unsigned coefficient=index/2;
                if(m.kind!=TypedMatrixKind::Mixed && m.kind!=TypedMatrixKind::Lstm) continue;
                if(coefficient<m.weights || coefficient>=m.weights+m.rows*(m.columns+1)) continue;
                const unsigned row=(coefficient-m.weights)/(m.columns+1),col=(coefficient-m.weights)%(m.columns+1);
                if(col==m.columns) continue;
                const auto mean=feature_means[typed_graph.feature_mean_offsets[mi]+col];
                const bool real=m.kind==TypedMatrixKind::Lstm && row<3*typed_width;
                const auto derivative=real?typed_test::D{index%2?mean.imag():mean.real(),0}:
                    (index%2?typed_test::D{-mean.imag(),mean.real()}:mean);
                direction=std::pair{m.weights+row*(m.columns+1)+m.columns,derivative};
            }
            const auto loss=[&](float value) {
                weights[index]=value;auto shift=direction;if(shift) shift->second*=-(double(value)-old);
                return typed_test::loss(weights,*sequence,detached,{},shift);
            };
            const double plus=loss(high),minus=loss(low);weights[index]=old;
            const double numerical=(plus-minus)/(double(high)-low),analytic=average[index];
            std::cout<<"Gradient "<<index<<" GPU="<<analytic<<" FP64_finite_difference="<<numerical<<"\n";
            if(index>=2*typed_graph.clock_weights) require(std::abs(numerical)>1.e-9,"Clock derivative fixture has insufficient signal");
            require(std::abs(analytic-numerical)<1.e-9+std::abs(numerical)*.03,"Typed GPU recurrent derivative mismatch");
        }
        const auto averageHash=hash_bytes(std::as_bytes(std::span(average)));
        require(gpu->submit_autonomous_training(candidate,*sequence,0,2),"Typed rejected-candidate trial failed");
        wait([&]{return gpu->read_autonomous_training(resident);});
        require(gpu->read_autonomous_average(0,average),"Rejected average readback failed");
        require(hash_bytes(std::as_bytes(std::span(average)))==averageHash,"Rejected candidate committed Grokfast state");
        const auto rejectedHash=hash_bytes(std::as_bytes(std::span(resident)));
        require(gpu->submit_autonomous_training(candidate,*sequence,0,2),"Typed repeated rejected-candidate trial failed");
        wait([&]{return gpu->read_autonomous_training(resident);});
        require(hash_bytes(std::as_bytes(std::span(resident)))==rejectedHash,
            "Rejected candidate changed Adam moments or its class-local step counter");
        require(gpu->submit_autonomous_training((*bank)[1],*sequence,1,1),"Typed second-class Adam trial failed");
        wait([&]{return gpu->read_autonomous_training(resident);});
        require(std::abs(resident[primary_bias]-((*bank)[1][primary_bias]+.0005f))<5.e-7f,
            "A class inherited another class's Adam moments or step counter");
        // Reverse a supervised label after one accepted step. The raw gradient
        // now changes sign while its EMA retains the preceding negative sign.
        // Check the actual second Adam update, including moments and correction,
        // so a low-pass/fast-residual mixup cannot pass on the identical first step.
        const double prior_average=average[primary_bias];
        for(auto &step:sequence->steps) step.behavior.semantic_requests&=~(1U<<AutoPrimary);
        require(gpu->submit_autonomous_weights_inference(candidate,2,first_input),"Raw pre-commit inference failed");
        wait([&]{return gpu->read_autonomous_inference(one);});
        const auto before_commit=output[0];
        require(gpu->submit_autonomous_training(candidate,*sequence,0,2),"Typed filter reversal submission failed");
        wait([&]{return gpu->read_autonomous_training(resident);});
        // An outstanding proposal must survive resident-cache aging by other roles.
        for(unsigned i=0;i<18;++i) {
            require(gpu->submit_autonomous_inference(banks,std::span(all_inputs).subspan(1,1)),"Interleaved inference rejected");
            wait([&]{return gpu->read_autonomous_inference(one);});
        }
        gpu->commit_autonomous_update(3);
        bool duplicate=false;
        try { gpu->commit_autonomous_update(4); } catch(const std::logic_error &) {duplicate=true;}
        require(duplicate,"A committed update was accepted a second time");
        require(gpu->submit_autonomous_weights_inference(candidate,3,first_input),"Raw post-commit inference failed");
        wait([&]{return gpu->read_autonomous_inference(one);});
        require(deviation(output[0],before_commit)==0,"Old raw storage inherited a committed proposal's revision");
        require(gpu->read_autonomous_average(0,average),"Typed reversal EMA readback failed");
        const double next_average=average[primary_bias];
        const double raw=(next_average-double(filter.decay)*prior_average)/(1.-double(filter.decay));
        const double first=(fast?1.:1.+filter.gain)*prior_average;
        const double second=raw+filter.gain*(fast?raw-next_average:next_average);
        const double moment=(.9*(.1*first)+.1*second)/(1.-.9*.9);
        const double variance=(.999*(.001*first*first)+.001*second*second)/(1.-.999*.999);
        const double expected_second=candidate[primary_bias]-.0005*moment/(std::sqrt(variance)+1.e-8);
        require(prior_average<0 && raw>0 && next_average<0,"Typed reversal fixture lacks opposing raw/slow gradients");
        require(std::abs(resident[primary_bias]-expected_second)<5.e-7,"Typed gradient component or second Adam step mismatch");
        require(fast?resident[primary_bias]<candidate[primary_bias]:resident[primary_bias]>candidate[primary_bias],
            "Typed gradient filter did not produce its expected reversal response");
        std::cout<<"Filter="<<(fast?"fast_residual":"slow_mean")<<" reversal_raw="<<raw
                 <<" reversal_ema="<<next_average<<" filtered="<<second<<'\n';
        if(argc>2 && std::string_view(argv[1])=="--checkpoint") {
            // The full-bank reader must preserve raw centered biases beyond
            // the coefficient cap when the player resumes training.
            const auto raw_bias=2*typed_graph.matrices[0].columns;
            (*bank)[0][raw_bias]=12.f;(*bank)[classes-1][raw_bias+1]=-16.f;
            for(unsigned role=0;role<classes;++role) hashes[role]=hash_bytes(std::as_bytes((*bank)[role]));
            const std::filesystem::path path=argv[2];std::filesystem::create_directories(path.parent_path());
            { std::ofstream stream(path,std::ios::binary);write_checkpoint(stream,spec,*bank,123456,{});require(bool(stream),"Typed checkpoint write failed"); }
            (*bank)[0][0]+=1.f;
            std::ifstream stream(path,std::ios::binary);const auto header=read_checkpoint_header(stream);require(header.has_value(),"Typed checkpoint header invalid");
            require(read_checkpoint_weights(stream,spec,*bank,*header),"Typed checkpoint round trip failed");
            for(unsigned role=0;role<classes;++role) require(hash_bytes(std::as_bytes((*bank)[role]))==hashes[role],"Typed checkpoint changed a class bank");
            auto wrong=*header;wrong.version=combat_model(WeightSet::AutonomousComplex).version;
            require(!read_checkpoint_weights(stream,spec,*bank,wrong),"Typed checkpoint accepted a legacy graph");
            std::cout<<"Checkpoint round trip preserved seven independent class banks\n";
        }
        std::cout<<"Typed recurrent GPU learning, class isolation and Grokfast acceptance checks passed\n";return 0;
    } catch(const std::exception &failure) { std::cerr<<failure.what()<<"\n";return 1; }
}
