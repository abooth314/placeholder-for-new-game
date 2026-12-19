#include "ai/typed_policy.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <random>
#include <stdexcept>

namespace ai=curved::combat_ai;
using Z=std::complex<float>;
using J=nlohmann::json;
namespace {
void need(bool value,const char *message){if(!value)throw std::runtime_error(message);}
bool same(float a,float b){return std::bit_cast<std::uint32_t>(a)==std::bit_cast<std::uint32_t>(b);}
bool same(Z a,Z b){return same(a.real(),b.real())&&same(a.imag(),b.imag());}
bool zero(Z z){return z.real()==0.f&&z.imag()==0.f;}
template<class F>void rejects(F f){bool rejected=false;try{f();}catch(const std::exception &){rejected=true;}need(rejected,"Expected typed motor option rejection");}
Z legacy_decode(Z move){const float length=std::abs(move);return length>1.e-8f?move*(std::tanh(length)/length):move;}
Z legacy_inverse(Z move){const float length=std::abs(move),scale=length>1.e-8f?std::atanh(std::min(.98f,length))/length:1.f;
    return {move.real()*scale,move.imag()*scale};}
double norm(Z z){return std::hypot(double(z.real()),double(z.imag()));}
}
void typed_idle_control_tests(){
    J checks=J::array();const auto checked=[&](const char *label){checks.push_back({{"test",label},{"passed",true}});};
    const ai::TypedControlOptions old{},idle{1.3f};
    for(float radius:{-1.f,std::nextafter(4.f,std::numeric_limits<float>::infinity()),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})
        rejects([&]{ai::validate_typed_control_options({radius});});
    ai::validate_typed_control_options(old,false);rejects([&]{ai::validate_typed_control_options(idle,false);});
    rejects([&]{ai::decode_typed_body_move({std::numeric_limits<float>::infinity(),0},idle);});
    rejects([&]{ai::encode_typed_body_move({0,std::numeric_limits<float>::quiet_NaN()},idle);});
    checked("finite_bounded_typed_only_options_and_nonfinite_new_contract_inputs");
    for(Z z:std::array<Z,9>{Z{0,-0.f},Z{1.e-30f,-1.e-30f},Z{1.e-10f,0},Z{1.e-8f,0},
        Z{std::nextafter(1.e-8f,1.f),1.e-10f},Z{.1f,-.3f},Z{1,2},Z{-20,30},Z{50,-70}})
        need(same(ai::decode_typed_body_move(z),legacy_decode(z))&&same(ai::decode_typed_body_move(z,old),legacy_decode(z)),"Radius0 decoder changed legacy float bits");
    for(Z m:std::array<Z,7>{Z{0,-0.f},Z{1.e-30f,0},Z{1.e-8f,-1.e-8f},Z{.1f,.3f},Z{-.7f,0},Z{0,.98f},Z{1,1}})
        need(same(ai::encode_typed_body_move(m),legacy_inverse(m))&&same(ai::encode_typed_body_move(m,old),legacy_inverse(m)),"Radius0 inverse changed legacy float bits");
    checked("literal_legacy_decode_and_inverse_exact_bits_including_tiny_and_signed_zero");
    for(float radius:{.05f,1.3f,4.f}){
        const ai::TypedControlOptions option{radius};
        need(zero(ai::decode_typed_body_move({radius,0},option))&&zero(ai::decode_typed_body_move({-radius,0},option))&&
            zero(ai::decode_typed_body_move({std::nextafter(radius,0.f),0},option)),"Closed idle disk did not decode to exact zero");
        need(!zero(ai::decode_typed_body_move({std::nextafter(radius,std::numeric_limits<float>::infinity()),0},option)),"First outside radius still idle");
        for(float angle:{0.f,.3f,1.2f,2.5f,-2.2f}){
            const Z boundary=std::polar(radius,angle);const bool expected_idle=norm(boundary)<=double(radius);
            need(zero(ai::decode_typed_body_move(boundary,option))==expected_idle,"FP32 directional boundary disagrees with specified double hypot comparison");
            for(float speed:{0.f,1.e-30f,1.e-9f,1.e-7f,1.e-4f,.1f,.7f,.8f,.98f,1.2f}){
                const Z m=std::polar(speed,angle),latent=ai::encode_typed_body_move(m,option),decoded=ai::decode_typed_body_move(latent,option);
                if(speed==0)need(zero(latent)&&zero(decoded),"Idle center did not encode/decode exact zero");
                else need(norm(latent)>radius&&!zero(decoded),"Nonzero inverse rounded into the idle disk");
                const double magnitude=norm(m),target=std::min(double(.98f),magnitude);
                const Z desired=magnitude?Z{float(double(m.real())*target/magnitude),float(double(m.imag())*target/magnitude)}:Z{};
                need(norm(decoded-desired)<3.e-6&&std::isfinite(decoded.real())&&std::isfinite(decoded.imag())&&norm(decoded)<=1.000001,
                    "New inverse/decoder exceeded declared FP32 absolute roundtrip tolerance");
            }
        }
    }
    checked("closed_idle_region_FP32_boundaries_nonzero_inverse_roundtrip_and_radial_range");
    ai::AutonomousBehavior behavior;behavior.controls={.125f,-.25f,.7f,-.4f};behavior.value=3.25f;behavior.log_probability=-4.5f;
    behavior.focus=2;behavior.goal=3;behavior.goal_active=1;behavior.weapon=7;behavior.triggers=5;behavior.semantic_requests=19;
    const auto identity=ai::retarget_typed_body_behavior(behavior,old,old),converted=ai::retarget_typed_body_behavior(behavior,old,idle);
    for(unsigned i=0;i<4;++i)need(same(identity.controls[i],behavior.controls[i]),"Identical-contract retargeting changed source label bits");
    need(same(converted.controls[0],behavior.controls[0])&&same(converted.controls[1],behavior.controls[1])&&same(converted.value,behavior.value)&&
        same(converted.log_probability,behavior.log_probability)&&converted.focus==behavior.focus&&converted.goal==behavior.goal&&converted.goal_active==behavior.goal_active&&
        converted.weapon==behavior.weapon&&converted.triggers==behavior.triggers&&converted.semantic_requests==behavior.semantic_requests,"Retargeting changed non-body labels");
    need(norm(ai::decode_typed_body_move({converted.controls[2],converted.controls[3]},idle)-legacy_decode({behavior.controls[2],behavior.controls[3]}))<3.e-6,
        "Retargeted body label did not preserve physical intended motion");
    checked("transient_retargeting_preserves_all_other_fields_and_same_contract_bits");
    ai::AutonomousObservation observation;observation.trigger_mask=0;observation.weapon_mask=1;observation.self[ai::AutoLookRateLimit]=2;
    ai::AutonomousAction desired;desired.move={-.5f,.3f};desired.look={.2f,-.4f};ai::AutonomousBehavior legacy_label,new_label;
    ai::typed_teaching_behavior(observation,desired,true,legacy_label);ai::typed_teaching_behavior(observation,desired,true,new_label,idle);
    need(same(legacy_label.controls[2],legacy_inverse(desired.move).real())&&same(legacy_label.controls[3],legacy_inverse(desired.move).imag())&&
        norm(ai::decode_typed_body_move({new_label.controls[2],new_label.controls[3]},idle)-desired.move)<3.e-6,"Online teaching did not use matching motor inverse");
    checked("online_teacher_uses_declared_inverse_legacy_default_unchanged");
    ai::AutonomousOutput output;output.typed_clocked=true;output.heads[0]={.2f,-.3f};output.heads[1]={1.e-5f,-1.e-5f};
    std::mt19937 frozen_a(17),frozen_b(17);ai::AutonomousBehavior ba,bb;
    const auto residual=ai::sample_typed_action(observation,output,false,false,ai::autonomous_none,frozen_a,ba,old);
    const auto stopped=ai::sample_typed_action(observation,output,false,false,ai::autonomous_none,frozen_b,bb,idle);
    need(!zero(residual.move)&&zero(stopped.move)&&same(residual.look,stopped.look)&&frozen_a==frozen_b&&ba.controls==bb.controls,
        "Frozen residual/idle basin or other controls changed unexpectedly");
    checked("Frozen_is_mean_only_and_new_decoder_supplies_an_open_idle_basin");
    output.heads[1]={};std::mt19937 random_a(99190),random_b(99190);unsigned legacy_idle=0,new_idle=0;constexpr unsigned trials=100000;
    for(unsigned i=0;i<trials;++i){ai::AutonomousBehavior a,b;
        const auto before=ai::sample_typed_action(observation,output,true,false,ai::autonomous_none,random_a,a,old);
        const auto after=ai::sample_typed_action(observation,output,true,false,ai::autonomous_none,random_b,b,idle);
        for(unsigned c=0;c<4;++c)need(same(a.controls[c],b.controls[c]),"Decoder changed sampled raw latents/RNG ordering");
        need(same(a.log_probability,b.log_probability)&&same(before.look,after.look)&&before.triggers==after.triggers&&before.semantic_requests==after.semantic_requests&&
            before.focus_index==after.focus_index&&before.goal_index==after.goal_index,"Decoder changed Gaussian logp or other output heads");
        legacy_idle+=zero(before.move);new_idle+=zero(after.move);
    }
    const double observed=double(new_idle)/trials,ideal=1-std::exp(-double(idle.body_idle_radius)*idle.body_idle_radius/(2*.35*.35));
    need(random_a==random_b&&legacy_idle<10&&observed>.9983&&observed<.9996,"Seeded Gaussian sampling did not demonstrate post-sampling idle mass");
    checked("seeded_Learn_Gaussian_post_sampling_idle_mass_raw_latent_logp_and_RNG_parity");
    std::cout<<J{{"schema","typed-idle-control-cpu-tests-v1"},{"passed",true},{"checks",checks},{"trials",trials},{"seed",99190},
        {"legacy_exact_idle_samples",legacy_idle},{"new_exact_idle_samples",new_idle},{"observed_idle_fraction",observed},{"ideal_Gaussian_idle_fraction",ideal},
        {"radius",idle.body_idle_radius},{"radius_f32_bits",std::bit_cast<std::uint32_t>(idle.body_idle_radius)},
        {"native_worlds_created",0},{"models_loaded",0},{"GPU_used",false},
        {"limits","Deterministic seeded CPU check, not a Gaussian tail guarantee or a native Mount/route/performance qualification"}}.dump(2)<<'\n';
}
