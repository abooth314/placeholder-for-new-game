#include "ai/typed_policy.hpp"
#include "typed_policy_loss_checks.hpp"
#include "typed_io_checks.hpp"
#include "ai/combat_models.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace curved::combat_ai;
namespace {
void require(bool value,const char *message) { if(!value) throw std::runtime_error(message); }
void near(float a,float b,float tolerance,const char *message) { require(std::abs(a-b)<=tolerance,message); }
void encoding() {
    const auto used=typed_used_columns();
    std::cout<<"typed_columns "<<used[0]<<" "<<used[1]<<"\n";
    require(used[0]==typed_self_columns && used[1]==typed_object_columns,"Unqualified typed schema padding");
    const auto &schema=typed_feature_schema();
    require(schema.size()==typed_input_columns,"Schema/packet size mismatch");
    require(std::ranges::none_of(schema,[](const auto &f){return f.kind==TypedFeatureKind::Padding;}),"Semantic packet contains implicit padding fields");
    auto o=std::make_unique<AutonomousObservation>();auto packet=std::make_unique<TypedPacket>();
    o->self[AutoHealth]=25;o->self[AutoMaxHealth]=100;o->self[AutoYaw]=1.2f;
    o->self[AutoVelocityForward]=3;o->self[AutoVelocityRight]=4;
    o->typed.self.valid=1;o->typed.self.support[0]=1;
    o->self[AutoTerrainBegin+1]=1;
    encode_typed_observation(*o,*packet);
    const auto field=[&](const char *name) {
        const auto it=std::ranges::find(schema,std::string(name),&TypedFeature::name);
        require(it!=schema.end(),"Missing named typed feature");return (*packet)[it-schema.begin()];
    };
    near(std::abs(field("self.health")),.5f*std::asinh(1.f),1.e-6f,"Pool capacity lost");
    near(std::arg(field("self.health")),std::numbers::pi_v<float>*.25f,1.e-6f,"Pool fullness phase lost");
    near(std::abs(field("self.yaw")),1.f,1.e-6f,"Yaw unit magnitude lost");
    near(std::arg(field("self.yaw")),1.2f,1.e-6f,"Yaw phase distorted");
    near(std::arg(field("self.velocity.fr")),std::atan2(4.f,3.f),1.e-6f,"Vector direction distorted");
    near(field("self.grounded").real(),-1,0,"Known false lost its sign");
    near(field("self.terrain.0").imag(),.25f,1.e-6f,"Flat terrain clearance disappeared");
    for(unsigned i=typed_self_columns;i<typed_input_columns;++i) require((*packet)[i]==std::complex<float>{},"Absent object is not zero padded");
    o->objects[0][AutoPresent]=1;o->typed.objects[0].valid=1;o->typed.objects[0].identity=(1ULL<<60)+33;
    encode_typed_observation(*o,*packet);
    const auto identity=field("object.0.identity.0");
    near(std::abs(identity),1,1.e-6f,"Full identity not represented");
    o->typed.objects[0].identity=33;encode_typed_observation(*o,*packet);
    require(std::abs(identity-field("object.0.identity.0"))>.01f,"High identity bits lost");
    require(!combat_model(WeightSet::AutonomousTypedClocked).shared,"Typed classes share parameters");
    o->typed.self.timers[TypedMount]={2.f,4.f,1,1};encode_typed_observation(*o,*packet);
    near(std::arg(field("self.mount.cast")),std::numbers::pi_v<float>*.5f,1.e-6f,"Timer progress phase lost");
    const auto duration_radius=std::abs(field("self.mount.cast"));
    o->typed.self.timers[TypedMount]={1.f,2.f,1,1};encode_typed_observation(*o,*packet);
    require(std::abs(field("self.mount.cast"))<duration_radius,"Timer total duration erased");
    o->typed.self.timers[TypedMount].duration_known=0;encode_typed_observation(*o,*packet);
    require(field("self.mount.cast")==std::complex<float>{} && field("self.mount.cast.remaining").real()>0,"Unknown duration erased remaining time or invented progress");
    o->typed.self.capabilities=0x80000001U;encode_typed_observation(*o,*packet);
    near(field("self.capability.0").real(),1,0,"Low capability bit lost");near(field("self.capability.31").real(),1,0,"High capability bit lost");
    o->self[AutoYaw]=-std::numbers::pi_v<float>+1.e-5f;encode_typed_observation(*o,*packet);const auto wrap=field("self.yaw");
    o->self[AutoYaw]=std::numbers::pi_v<float>+1.e-5f;encode_typed_observation(*o,*packet);
    require(std::abs(wrap-field("self.yaw"))<1.e-5f,"Yaw wrap introduced a discontinuity");
    o->trigger_mask=0;o->weapon_mask=(1U<<static_cast<unsigned>(Intent::Heal))|(1U<<static_cast<unsigned>(Intent::Rune));
    const auto mask=typed_request_mask(*o);require((mask&(1U<<14)) && (mask&(1U<<16)),"Canonical healing/rune requests lost eligibility");
    AutonomousOutput out;out.typed_clocked=true;out.request_logits.fill(-20);out.request_logits[14]=out.request_logits[16]=20;
    out.focus_logits.fill(-20);out.focus_logits.back()=0;out.goal_logits=out.focus_logits;
    std::mt19937 random(731);AutonomousBehavior behavior;const auto action=sample_typed_action(*o,out,false,false,64,random,behavior);
    require(action.weapon==0 && action.semantic_requests==((1U<<14)|(1U<<16)),"Typed requests reintroduced a categorical action selector");
    std::array<std::uint64_t,3> slots{};const std::array<std::uint64_t,3> first{71,19,811};
    for(auto id:first) typed_bind_slot(slots,id);
    const auto old=slots;const std::array<std::uint64_t,3> reordered{811,71,19};typed_retain_slots(slots,reordered);
    for(auto id:reordered) typed_bind_slot(slots,id);require(slots==old,"Object reordering moved persistent typed slots");
    const std::array<std::uint64_t,3> replacement{71,9001,811};typed_retain_slots(slots,replacement);typed_bind_slot(slots,9001);
    require(slots[0]==71 && slots[1]==9001 && slots[2]==811,"A new object displaced an unrelated persistent identity");
    o->typed.self.resource=6;encode_typed_observation(*o,*packet);const auto energy=field("self.resource_kind.6");
    o->typed.self.resource=99;encode_typed_observation(*o,*packet);
    require(energy.real()==1 && field("self.resource_kind.6").real()==-1 && field("self.resource_kind.7").real()==1,
        "Energy aliases an unknown resource category");
    o->typed.objects[0].actor=0;o->typed.objects[0].state_known=0;o->typed.objects[0].variant=3;
    encode_typed_observation(*o,*packet);
    near(field("object.0.scene.variant.3").real(),1,0,"A public landmark variant was erased with its hidden changing state");
}
void derivatives() {
    for(auto kind:{TypedActivation::RadialTanh,TypedActivation::SplitSiLU,TypedActivation::CReLU,TypedActivation::Cardioid,TypedActivation::Linear})
        for(const auto z:{std::complex<float>{.3f,-.7f},std::complex<float>{-1.2f,.4f},std::complex<float>{.001f,-.002f}}) {
            const std::complex<float> dy{.31f,-.27f};const auto analytic=typed_activation_backward(z,dy,kind);
            const auto loss=[&](std::complex<float> x) { return std::real(std::conj(dy)*typed_activate(x,kind)); };
            constexpr float e=1.e-4f;
            near(analytic.real(),(loss(z+std::complex<float>{e,0})-loss(z-std::complex<float>{e,0}))/(2*e),.003f,"Activation real derivative mismatch");
            near(analytic.imag(),(loss(z+std::complex<float>{0,e})-loss(z-std::complex<float>{0,e}))/(2*e),.003f,"Activation imaginary derivative mismatch");
        }
    for(float p:{.1f,.3f,.7f}) {
        constexpr float e=1.e-4f;
        near(typed_clock_gate_derivative(p),(typed_clock_gate(p+e)-typed_clock_gate(p-e))/(2*e),.003f,"Clock gate derivative mismatch");
    }
    for(float theta:{-2.f,0.f,2.f}) {
        constexpr float e=1.e-3f;
        near(typed_clock_phase_derivative(theta),(1.f/typed_clock_period(theta+e)-1.f/typed_clock_period(theta-e))/(2*e),1.e-4f,"Clock period derivative mismatch");
    }
}
void parameter_validation() {
    const auto &spec=combat_model(WeightSet::AutonomousTypedClocked);
    std::vector<float> weights(spec.parameters_per_class());
    require(valid_model_weights(weights,spec),"Typed zero parameters rejected");
    for(unsigned layer=0;layer<7;++layer) {
        const auto &matrix=typed_graph.matrices[layer];
        const auto bias=2*(matrix.weights+(matrix.rows-1)*(matrix.columns+1)+matrix.columns);
        weights[bias]=12.f;weights[bias+1]=-16.f;
        require(valid_model_weights(weights,spec),"Centered raw bias incorrectly hit coefficient limit");
        weights[bias]=std::numeric_limits<float>::infinity();
        require(!valid_model_weights(weights,spec),"Infinite centered bias accepted");
        weights[bias]=0;weights[bias+1]=std::numeric_limits<float>::quiet_NaN();
        require(!valid_model_weights(weights,spec),"NaN centered bias accepted");
        weights[bias+1]=0;
    }
    const auto rejected=[&](unsigned word) {
        weights[word]=8.01f;
        require(!valid_model_weights(weights,spec),"Typed coefficient/head/clock limit was weakened");
        weights[word]=0;
    };
    rejected(0);
    for(unsigned layer=7;layer<9;++layer) {
        const auto &matrix=typed_graph.matrices[layer];
        rejected(2*matrix.weights);rejected(2*(matrix.weights+matrix.columns));
    }
    rejected(2*typed_graph.clock_weights);
    require(!valid_model_weights(std::span(weights).first(weights.size()-1),spec),"Malformed typed parameter span accepted");
    const auto &legacy=combat_model(WeightSet::AutonomousComplex);
    const std::array<float,2> legacy_bias{0,8.01f};
    require(!valid_model_weights(legacy_bias,legacy),"Legacy autonomous weight limit changed");
}
}
int main() {
    try { curved::typed_test::policy_losses();encoding();curved::typed_test::io_contract();derivatives();parameter_validation();std::cout<<"Typed loss, I/O, encoding, activation and parameter validation checks passed\n";return 0; }
    catch(const std::exception &error) { std::cerr<<error.what()<<"\n";return 1; }
}
