#include "typed_policy_loss_checks.hpp"
#include "app/typed_gpu_device.hpp"
#include "app/typed_gpu_program.hpp"
#include "app/autonomous_gpu_program.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
using namespace curved::combat_ai;
namespace typed=curved::typed_gpu_detail;
namespace legacy=curved::combat_ai::autonomous_graph;
namespace gpu=curved::typed_device;
using Z=std::complex<float>;
constexpr unsigned frames=autonomous_sequence_steps, t=autonomous_burn_in;

void check(double actual,double expected,const char *what,double relative=2e-5) {
    // No absolute epsilon. A rounded zero must fail even at a gap of 80.
    if(!std::isfinite(actual) || std::abs(actual-expected)>relative*std::abs(expected)) {
        std::cerr<<what<<" expected "<<expected<<" got "<<actual<<'\n';
        throw std::runtime_error("Policy loss mismatch");
    }
}

// Execute the production ActorCritic entries with a single active row,
// injecting scores after the forward pass. No optimizer or model is involved.
struct Fixture {
    gpu::Device &device;
    bool modern;
    unsigned width,head,pointer,stride;
    gpu::Com<ID3D11ComputeShader> shader;
    gpu::Com<ID3D11Buffer> constants,read_grad,read_metrics;
    gpu::Buffer nodes,grad,replay,output;
    std::vector<Z> scores,derivatives;
    std::vector<float> records;
    std::array<float,autonomous_training_metrics> metrics{};
    AutonomousReplayStep step{};

    Fixture(gpu::Device &d,bool use_typed):device(d),modern(use_typed),
        width(modern?typed_graph.nodes:unsigned(legacy::Nodes)),
        head(modern?typed_graph.matrices[typed_graph.head_matrix].output:unsigned(legacy::Heads)),
        pointer(modern?typed_graph.pointer_logits:unsigned(legacy::PointerLogits)),
        stride(modern?typed::replay_floats:legacy::replay_floats),
        shader(d.compile(modern?typed::shader_source():curved::autonomous_gpu_detail::shader_source(),"ActorCritic")),
        read_grad(d.staging(width*sizeof(Z))),read_metrics(d.staging(sizeof(metrics))),
        nodes(d.buffer(frames*width,sizeof(Z),true,false,true)),grad(d.buffer(frames*width,sizeof(Z),true,false,true)),
        replay(d.buffer(frames*stride,sizeof(float),false,true,false)),
        output(d.buffer(autonomous_training_metrics,sizeof(float),false,false,true)),
        scores(width),derivatives(width),records(frames*stride) {
        typed::Constants c;
        c.training=1;c.learning_rows=1;
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(c);desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA data{};data.pSysMem=&c;
        ID3D11Buffer *raw=nullptr;
        gpu::checked(d.device->CreateBuffer(&desc,&data,&raw),"Loss test constants");
        constants.reset(raw);
    }
    void reset() {
        step=AutonomousReplayStep{};
        step.active=step.supervised=1;
        step.observation.trigger_mask=step.observation.weapon_mask=0;
        std::fill(scores.begin(),scores.end(),Z{});
        std::fill_n(scores.begin()+pointer,130,Z(-1e30f,0));
        scores[pointer+64]=scores[pointer+129]=0;
    }
    void dispatch() {
        auto *row=records.data()+t*stride;
        if(modern) {
            TypedPacket packet{};
            typed::pack_step(step,{row,stride},packet);
        } else std::memcpy(row,&step,sizeof(step));
        auto *ctx=device.context.get();
        const UINT clear[4]={};
        ctx->ClearUnorderedAccessViewUint(nodes.write.get(),clear);
        ctx->ClearUnorderedAccessViewUint(grad.write.get(),clear);
        const UINT bytes=width*sizeof(Z);
        D3D11_BOX frame{t*bytes,0,0,(t+1)*bytes,1,1};
        ctx->UpdateSubresource(nodes.data.get(),0,&frame,scores.data(),0,0);
        ctx->UpdateSubresource(replay.data.get(),0,nullptr,records.data(),0,0);
        auto *cb=constants.get();auto *srv=replay.read.get();
        ID3D11UnorderedAccessView *views[]={nodes.write.get(),grad.write.get(),nullptr,output.write.get()};
        ctx->CSSetConstantBuffers(0,1,&cb);
        ctx->CSSetShaderResources(2,1,&srv);
        ctx->CSSetUnorderedAccessViews(0,4,views,nullptr);
        ctx->CSSetShader(shader.get(),nullptr,0);
        ctx->Dispatch(1,1,1);
        ctx->ClearState();
        ctx->CopySubresourceRegion(read_grad.get(),0,0,0,0,grad.data.get(),0,&frame);
        ctx->CopyResource(read_metrics.get(),output.data.get());
        const auto read=[&](ID3D11Buffer *from,void *to,unsigned size) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            gpu::checked(ctx->Map(from,0,D3D11_MAP_READ,0,&mapped),"Loss test readback");
            std::memcpy(to,mapped.pData,size);
            ctx->Unmap(from,0);
        };
        read(read_grad.get(),derivatives.data(),bytes);
        read(read_metrics.get(),metrics.data(),sizeof(metrics));
        check(metrics[AutoTrainDemonstrationSteps],step.supervised,"Demonstration count");
        check(metrics[AutoTrainSteps],1-step.supervised,"Policy count");
    }
    double gradient(unsigned i) const { return derivatives[i].real(); }
    double loss() const { return metrics[AutoTrainDemonstrationLoss]; }
};

void pointers(Fixture &f) {
    const unsigned i=f.pointer;
    const double scale=f.modern?1:.5;
    for(const double gap:{0.,1.,8.,16.,16.5,17.,18.,30.,50.,80.}) {
        f.reset();
        f.scores[i]=float(gap/2);f.scores[i+3]=f.scores[i+64]=float(-gap/2);
        f.step.behavior.focus=0;
        f.dispatch();
        const double w=std::exp(-gap),g=scale*w/(1+2*w);
        check(f.loss(),scale*std::log1p(2*w),"Three-way loss");
        check(f.gradient(i),-2*g,"Winning focus");
        check(f.gradient(i+3),g,"Rival focus");
        check(f.gradient(i+64),g,"None");
        check(f.gradient(i+1),0,"Masked focus");
        check(f.gradient(i)+f.gradient(i+3)+f.gradient(i+64),0,"Gradient sum");
    }
    f.reset();
    f.scores[i]=1009;f.scores[i+64]=991;f.step.behavior.focus=0;
    f.scores[i+65]=991;f.scores[i+129]=1009;f.step.behavior.goal_active=1;
    f.dispatch();
    const double w=std::exp(-18.),g=w/(1+w);
    check(f.loss(),2*scale*std::log1p(w),"Shifted focus and goal");
    check(f.gradient(i),-scale*g,"Shifted focus");
    check(f.gradient(i+129),-scale*g,"Shifted None goal");
    check(f.gradient(i+65),scale*g,"Goal competitor");
    f.step.behavior.goal_active=0;
    f.step.behavior.focus=64;
    f.scores[i]=1500;
    f.dispatch();
    check(f.loss(),509*scale,"Confidently wrong focus");
    check(f.gradient(i),scale,"Wrong winner");
    check(f.gradient(i+64),-scale,"Wrong prediction target");
    check(f.gradient(i+65),0,"Inactive goal");
    f.reset();
    f.dispatch();
    check(f.loss(),0,"Only None");
    check(f.gradient(i+64),0,"Only None gradient");

    // A positive advantage gives -pg = 1. Include the actual entropy term.
    f.scores[i]=-18;
    f.step.supervised=0;f.step.reward=1;f.step.behavior.log_probability=-4;
    f.dispatch();
    check(f.metrics[AutoTrainMeanRho],1,"Importance weight");
    check(f.gradient(i),g*(1-.002*18*(1-g)),"Policy rival with entropy");
    check(f.gradient(i+64),-f.gradient(i),"Policy winner with entropy");
    f.step.reward=0;
    f.dispatch();
    check(f.gradient(i),-.002*18*g*(1-g),"Entropy-only rival");
    check(f.gradient(i+64),-f.gradient(i),"Entropy-only winner");
}

void buttons(Fixture &f) {
    const unsigned i=f.head+4+AutoPrimary;
    for(float z:{-80.f,-18.f,0.f,18.f,80.f}) for(bool positive:{false,true}) {
        f.reset();
        f.scores[i]=z;f.scores[i+1]=20;
        f.step.observation.trigger_mask=1u<<AutoPrimary;
        if(positive) f.step.behavior.semantic_requests=1u<<AutoPrimary;
        f.dispatch();
        const double margin=positive?z:-z,scale=positive?1:.125;
        const double error=(positive?-1.:1.)/(1+std::exp(margin));
        check(f.loss(),scale*std::log1p(std::exp(-margin)),"Request loss");
        check(f.gradient(i),scale*error,"Weighted request");
        check(f.gradient(i+1),0,"Masked request");
        check(policy_loss::binary_gradient(z,positive),error,"CPU binary gradient");
    }
}

void typed_output_gradients(Fixture &f) {
    // Exercise the replay packer and actual training shader even for requests
    // which have no positive labels in a particular corpus.
    constexpr std::array extras{Intent::Heal,Intent::Ward,Intent::Rune,Intent::Sneak,
                                Intent::Vanish,Intent::Bombard,Intent::Thrust};
    static_assert(autonomous_triggers+extras.size()==typed_requests);
    const auto critic=f.head+4+typed_requests;
    for(unsigned request=0;request<typed_requests;++request)for(bool positive:{false,true}) {
        f.reset();
        auto &o=f.step.observation;
        o.typed.self.valid=1;
        const auto bit=1U<<request;
        if(request<autonomous_triggers) {
            o.trigger_mask=bit;
            if(request==AutoSecondary)o.weapon_mask=1U<<unsigned(Intent::Secondary);
        } else o.weapon_mask=1U<<unsigned(extras[request-autonomous_triggers]);
        if(positive)f.step.behavior.semantic_requests=bit;
        f.step.behavior.triggers=f.step.behavior.semantic_requests&o.trigger_mask;
        f.scores[critic]=.75f;
        f.dispatch();
        for(unsigned j=0;j<typed_requests;++j)
            check(f.gradient(f.head+4+j),j==request?(positive?-.5:.0625):0.,"Isolated request derivative");
        check(f.gradient(critic),0.,"Demonstration touched critic");
        check(f.loss(),(positive?1.:.125)*std::log(2.),"Isolated request loss");
    }
    for(unsigned selected=0;selected<=autonomous_none;++selected) {
        f.reset();
        auto &b=f.step.behavior;b.focus=selected;b.goal=autonomous_none-selected;b.goal_active=1;
        for(unsigned j=0;j<=autonomous_none;++j) {
            if(j<autonomous_none) {
                auto &row=f.step.observation.objects[j];
                row[AutoPresent]=row[AutoFocusEligible]=row[AutoGoalEligible]=1;
            }
            f.scores[f.pointer+j]=f.scores[f.pointer+65+j]=0;
        }
        f.dispatch();
        check(f.loss(),2*std::log(65.),"Two independent pointer losses");
        for(unsigned j=0;j<=autonomous_none;++j) {
            check(f.gradient(f.pointer+j),1./65-(j==b.focus),"Focus row derivative");
            check(f.gradient(f.pointer+65+j),1./65-(j==b.goal),"Goal row derivative");
        }
    }
    f.reset();
    f.step.behavior.controls={.25f,-.5f,.75f,-1.f};
    f.dispatch();
    for(unsigned i=0;i<4;++i)check(f.gradient(f.head+i),-f.step.behavior.controls[i],"Signed control derivative");
    f.reset();f.step.supervised=0;f.step.discount=0;f.step.reward=-.5f;
    f.scores[critic]=.75f;f.step.behavior.log_probability=-4;
    f.dispatch();
    check(f.gradient(critic),.625,"Terminal value derivative");
    for(unsigned i=0;i<4+typed_requests;++i)check(f.gradient(f.head+i),0.,"Terminal masked policy derivative");
    std::cout<<"Typed ActorCritic gradients passed for 4 controls, 21 requests, both 65-way pointers and value.\n";
}

void legacy_actions(Fixture &f) {
    const unsigned i=f.head+2;
    const double w=std::exp(-18.),g=w/(1+w);
    for(unsigned chosen:{0u,31u}) {
        f.reset();
        f.step.observation.weapon_mask=1u|(1u<<31);
        f.step.behavior.weapon=chosen;
        f.scores[i+chosen]=18;f.scores[i+12]=1000;
        f.dispatch();
        const double scale=chosen?1.:.2;
        check(f.loss(),scale*std::log1p(w),"Masked action loss");
        check(f.gradient(i+chosen),-scale*g,"Action winner");
        check(f.gradient(i+31-chosen),scale*g,"Action rival");
        check(f.gradient(i+12),0,"Masked action");
        f.step.supervised=0;f.step.reward=1;f.step.behavior.log_probability=-4;
        f.dispatch();
        check(f.gradient(i+chosen),-g*(1-.002*18*(1-g)),"Sampled action with entropy");
    }
    f.reset();
    f.step.observation.trigger_mask=f.step.behavior.triggers=1u<<AutoUse;
    const unsigned button=i+autonomous_weapons+AutoUse;
    f.scores[button]=Z(0,4); // (16 - 4) * 1.5 = 18
    f.dispatch();
    check(f.loss(),std::log1p(w),"Radial trigger loss");
    check(f.gradient(button),0,"Trigger real component");
    check(f.derivatives[button].imag(),-12*g,"Trigger radial derivative");
    check(f.gradient(i),0,"Idle fallback");
}
} // namespace

void typed_policy_loss_gpu_tests() {
    curved::typed_test::policy_losses();
    gpu::Device device;
    std::cout<<device.name<<'\n';
    { Fixture f(device,true);pointers(f);buttons(f);typed_output_gradients(f); }
    { Fixture f(device,false);pointers(f);legacy_actions(f); }
    std::cout<<"Both ActorCritic shaders passed masked, saturated, tied and policy-gradient tests.\n";
}
