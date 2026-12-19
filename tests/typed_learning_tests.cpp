#include "app/typed_gpu.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/typed_policy.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>

using namespace curved::combat_ai;
namespace {
bool include_requests=true;
unsigned selected_model=0;
bool fine=false;
enum class SignalFeature { Flag,Phase,Pitch,Magnitude };
SignalFeature feature=SignalFeature::Flag;
unsigned control_axis() {return feature==SignalFeature::Pitch?1:0;}
float control_direction() {return feature==SignalFeature::Pitch?-1.f:1.f;}
void require(bool value,const char *message) { if(!value) throw std::runtime_error(message); }
template<class Poller> void wait(Poller poll) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(120);
    for(;;) {
        const auto result=poll();if(result==Poll::Ready) return;
        require(result==Poll::Busy,"Typed fitting GPU operation failed");
        require(std::chrono::steady_clock::now()<deadline,"Typed fitting GPU operation timed out");
        std::this_thread::yield();
    }
}
AutonomousObservation observation(bool signal) {
    AutonomousObservation o;
    o.self[AutoHealth]=o.self[AutoMaxHealth]=100;
    o.self[AutoStamina]=o.self[AutoMaxStamina]=100;
    o.self[AutoLookRateLimit]=4;o.self[AutoGrounded]=signal?1:0;
    if(feature==SignalFeature::Phase) {o.self[AutoGrounded]=1;o.self[AutoYaw]=(signal?1.f:-1.f)*(fine?.08f:.8f);}
    if(feature==SignalFeature::Pitch) {o.self[AutoGrounded]=1;o.self[AutoPitch]=(signal?1.f:-1.f)*(fine?.08f:.4f);}
    if(feature==SignalFeature::Magnitude) {
        o.self[AutoGrounded]=1;o.self[AutoMaxHealth]=signal?150:50;o.self[AutoHealth]=o.self[AutoMaxHealth]*.5f;
    }
    o.typed.self.valid=1;o.trigger_mask=include_requests?1U<<AutoPrimary:0;
    return o;
}
struct Prediction {
    float positive=0,negative=0,yaw_positive=0,yaw_negative=0;
    std::array<float,3> hidden{},cell{},difference{};
};
Prediction predict(Compute &gpu,std::span<const float> weights,std::uint64_t revision) {
    std::array<AutonomousInput,2> inputs;
    inputs[0].observation=observation(true);inputs[1].observation=observation(false);
    for(auto &input:inputs) input.model=selected_model;
    std::array<AutonomousOutput,2> outputs;
    Prediction result;
    for(unsigned t=0;t<32;++t) {
        require(gpu.submit_autonomous_weights_inference(weights,revision,inputs),"Typed fitting inference rejected");
        wait([&]{return gpu.read_autonomous_inference(outputs);});
        for(unsigned i=0;i<2;++i) inputs[i].memory=outputs[i].memory;
        if(t>=24) {
            result.positive+=typed_sigmoid(outputs[0].request_logits[AutoPrimary])/8;
            result.negative+=typed_sigmoid(outputs[1].request_logits[AutoPrimary])/8;
            result.yaw_positive+=(control_axis()?outputs[0].heads[0].imag():outputs[0].heads[0].real())/8;
            result.yaw_negative+=(control_axis()?outputs[1].heads[0].imag():outputs[1].heads[0].real())/8;
        }
    }
    for(unsigned stage=0;stage<3;++stage) {
        float h=0,c=0,d=0;
        for(unsigned i=0;i<2*typed_width;++i) {
            const auto at=2*stage*typed_width+i;
            const float x=outputs[0].memory[at],y=outputs[0].memory[2*typed_state_cells+at];
            h+=x*x;c+=y*y;const float delta=x-outputs[1].memory[at];d+=delta*delta;
        }
        result.hidden[stage]=std::sqrt(h/(2*typed_width));result.cell[stage]=std::sqrt(c/(2*typed_width));
        result.difference[stage]=std::sqrt(d/(2*typed_width));
    }
    return result;
}
void print(unsigned updates,const Prediction &p) {
    std::cout<<"updates="<<updates<<" request_true="<<p.positive<<" request_false="<<p.negative
             <<" control_axis="<<control_axis()<<" control_true="<<p.yaw_positive<<" control_false="<<p.yaw_negative<<'\n';
    std::cout<<"hidden_rms="<<p.hidden[0]<<','<<p.hidden[1]<<','<<p.hidden[2]
             <<" cell_rms="<<p.cell[0]<<','<<p.cell[1]<<','<<p.cell[2]
             <<" context_difference="<<p.difference[0]<<','<<p.difference[1]<<','<<p.difference[2]<<'\n';
}
}
int main(int argc,char **argv) {
    try {
        std::cout.setf(std::ios::unitbuf);
        bool filtered=true;unsigned maximum_updates=192;std::filesystem::path checkpoint;
        curved::TypedGradientFilter filter;
        for(int i=1;i<argc;++i) {
            if(std::string_view(argv[i])=="--plain-adam") filtered=false;
            else if(std::string_view(argv[i])=="--fast-gradients") filter.component=curved::TypedGradientComponent::FastResidual;
            else if(std::string_view(argv[i])=="--filter-gain" && i+1<argc) filter.gain=std::stof(argv[++i]);
            else if(std::string_view(argv[i])=="--controls-only") include_requests=false;
            else if(std::string_view(argv[i])=="--fine") fine=true;
            else if(std::string_view(argv[i])=="--feature" && i+1<argc) {
                const std::string_view value=argv[++i];
                if(value=="phase") feature=SignalFeature::Phase;
                else if(value=="pitch") feature=SignalFeature::Pitch;
                else if(value=="magnitude") feature=SignalFeature::Magnitude;
                else throw std::runtime_error("Unknown typed fitting feature");
            }
            else if(std::string_view(argv[i])=="--max-updates" && i+1<argc) maximum_updates=std::stoul(argv[++i]);
            else if(std::string_view(argv[i])=="--checkpoint" && i+1<argc) checkpoint=argv[++i];
            else if(std::string_view(argv[i])=="--class" && i+1<argc) selected_model=std::stoul(argv[++i]);
            else throw std::runtime_error("Unknown typed fitting option");
        }
        require(selected_model<classes && maximum_updates>=1 && maximum_updates<=512,"Bounded fitting class/update selection required");
        std::string error;auto gpu=curved::make_typed_gpu(error,true,filter);require(bool(gpu),error.c_str());
        gpu->configure_autonomous_training(false,filtered);
        std::cout<<"Gradient filter="<<(!filtered?"plain_adam":filter.component==curved::TypedGradientComponent::FastResidual?"fast_residual":"slow_mean")
                 <<" decay="<<filter.decay<<" gain="<<filter.gain<<'\n';
        const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);
        auto bank=std::make_unique<ModelWeights>(spec);
        if(checkpoint.empty()) initialize_model_weights(WeightSet::AutonomousTypedClocked,*bank,386031U);
        else {
            std::ifstream stream(checkpoint,std::ios::binary);const auto header=read_checkpoint_header(stream);
            require(header.has_value() && read_checkpoint_weights(stream,spec,*bank,*header),"Fitting requires a validated typed checkpoint");
            std::cout<<"Read-only checkpoint updates="<<header->progress.trained<<" class="<<selected_model<<'\n';
        }
        auto sequence=std::make_unique<AutonomousSequence>();
        std::vector<float> candidate(TypedLayout::real_parameters);
        std::uint64_t revision=1;
        auto prediction=predict(*gpu,(*bank)[selected_model],revision);print(0,prediction);
        unsigned updates=0;
        for(;updates<maximum_updates;) {
            const bool signal=updates%2==0;
            for(unsigned t=0;t<autonomous_sequence_steps;++t) {
                auto &step=sequence->steps[t];step={};step.active=1;step.supervised=1;
                step.observation=observation(signal);
                step.behavior.controls[control_axis()]=control_direction()*(signal?1.f:-1.f)*(fine?.04f:.35f);
                step.behavior.semantic_requests=signal?1U<<AutoPrimary:0;
                step.behavior.focus=step.behavior.goal=64;
            }
            const std::span<const float> weights=updates?std::span<const float>(candidate):(*bank)[selected_model];
            require(gpu->submit_autonomous_training(weights,*sequence,selected_model,revision),"Typed fitting batch rejected");
            wait([&]{return gpu->read_autonomous_training(candidate);});
            require(valid_model_weights(candidate,combat_model(WeightSet::AutonomousTypedClocked)),"Typed fitting produced invalid weights");
            gpu->commit_autonomous_update(++revision);++updates;
            if(updates==1 && filtered) {
                std::vector<float> gradient(TypedLayout::real_parameters);
                require(gpu->read_autonomous_average(selected_model,gradient),"Typed fitting gradient probe unavailable");
                for(unsigned layer=0;layer<typed_graph.matrices.size();++layer) {
                    const auto &m=typed_graph.matrices[layer];double squared=0;float maximum=0,step=0;
                    const unsigned first=2*m.weights,last=first+2*m.rows*(m.columns+1);
                    for(unsigned i=first;i<last;++i) {
                        squared+=double(gradient[i])*gradient[i];maximum=std::max(maximum,std::abs(gradient[i]));
                        step=std::max(step,std::abs(candidate[i]-(*bank)[selected_model][i]));
                    }
                    std::cout<<"layer="<<layer<<" gradient_rms="<<std::sqrt(squared/(last-first))
                             <<" gradient_max="<<maximum<<" maximum_step="<<step<<'\n';
                }
            }
            if(updates%16==0 || updates==maximum_updates) {
                // The original bank is intentionally unchanged. Evaluate the
                // accepted candidate even after a cache eviction or bank switch.
                prediction=predict(*gpu,candidate,revision);print(updates,prediction);
                if((!include_requests || (prediction.positive>.7f && prediction.negative<.3f)) &&
                   control_direction()*prediction.yaw_positive>(fine?.02f:.15f) &&
                   control_direction()*prediction.yaw_negative<-(fine?.02f:.15f)) break;
            }
        }
        require(!include_requests || (prediction.positive>.7f && prediction.negative<.3f),
            "Typed network failed to learn a conditional request through the actual three-LSTM stack");
        require(control_direction()*prediction.yaw_positive>(fine?.02f:.15f) &&
                control_direction()*prediction.yaw_negative<-(fine?.02f:.15f),
            "Typed network failed to learn signed controls through the actual three-LSTM stack");
        std::cout<<"PASS typed conditional learning: input flag, positive/negative request and signed control\n";
        return 0;
    } catch(const std::exception &failure) {std::cerr<<failure.what()<<'\n';return 1;}
}
