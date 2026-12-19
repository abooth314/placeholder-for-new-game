#pragma once
#include "ai/typed_activation_dataset.hpp"
#include "ai/typed_policy.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <unordered_map>

namespace curved::typed_test {
inline void schema_round_trip() {
    using namespace combat_ai;
    const auto &schema=typed_feature_schema();
    std::unordered_map<std::string,unsigned> index;
    if(schema.size()!=typed_input_columns) throw std::runtime_error("Wrong typed packet size");
    for(unsigned i=0;i<schema.size();++i)
        if(!index.emplace(schema[i].name,i).second) throw std::runtime_error("Duplicate typed column "+schema[i].name);
    auto packet=std::make_unique<TypedPacket>();
    for(float fraction:{0.f,.25f,.5f,.75f,.999f,1.f}) {
        const auto pool=typed_pool(100*fraction,100,100);
        const auto timer=typed_timer(10*(1-fraction),10,1);
        if(std::abs(typed_feature_phase(TypedFeatureKind::Pool,pool)/std::numbers::pi-fraction)>2.e-7 ||
           std::abs(typed_feature_phase(TypedFeatureKind::Timer,timer)/std::numbers::pi-fraction)>2.e-7)
            throw std::runtime_error("Pool or timer endpoint wrapped across the negative real axis");
    }
    if(typed_feature_phase(TypedFeatureKind::Angle,{-1.f,-1.e-8f})>=0 ||
       typed_feature_phase(TypedFeatureKind::Vector,{.25f,-.25f})>=0)
        throw std::runtime_error("Half-circle decoding changed a signed direction");
    auto value=[&](const std::string &name){return (*packet)[index.at(name)];};
    auto obs=std::make_unique<AutonomousObservation>();
    auto &o=*obs;o.typed.self.valid=o.typed.self.measurement_known=1;
    o.self[AutoCommandAccepted]=1;
    AutonomousOutput out;out.typed_clocked=true;out.request_logits.fill(5);
    std::mt19937 rng(156);
    // Pin the serialized order independently of the implementation's lookup table.
    constexpr std::array buttons{AutoJump,AutoSprint,AutoGuardButton,AutoUse,AutoRelease,AutoMount,
        AutoPrimary,AutoSecondary,AutoQuick,AutoRightBumper,AutoLeftBumper,AutoBothBumpers,AutoDismount,AutoFollowRoute};
    constexpr std::array extras{Intent::Heal,Intent::Ward,Intent::Rune,Intent::Sneak,Intent::Vanish,Intent::Bombard,Intent::Thrust};
    static_assert(buttons.size()+extras.size()==typed_requests);
    for(unsigned i=0;i<typed_requests;++i) {
        const unsigned bit=1U<<i;
        AutonomousAction teacher;
        o.trigger_mask=0;o.weapon_mask=1;
        if(i<buttons.size()) {
            teacher.triggers=o.trigger_mask=1U<<buttons[i];
            if(buttons[i]==AutoSecondary)o.weapon_mask|=1U<<unsigned(Intent::Secondary);
        }
        else {teacher.weapon=static_cast<unsigned>(extras[i-buttons.size()]);o.weapon_mask|=1U<<teacher.weapon;}
        o.typed.self.requested=o.typed.self.accepted=bit;
        encode_typed_observation(o,*packet);
        for(auto field:{"eligible","previous","accepted"}) for(unsigned j=0;j<typed_requests;++j)
            if(value(std::string("self.requests.")+field+"."+std::to_string(j))!=std::complex<float>{i==j?1.f:-1.f,0})
                throw std::runtime_error("Typed action input shifted at "+std::to_string(i));
        AutonomousBehavior behavior,label;
        const auto action=sample_typed_action(o,out,false,true,autonomous_none,rng,behavior);
        typed_teaching_behavior(o,teacher,true,label);
        if(action.semantic_requests!=bit || action.triggers!=o.trigger_mask || behavior.semantic_requests!=bit ||
           label.semantic_requests!=bit || typed_action_requests(teacher)!=bit || !valid_typed_behavior(o,behavior))
            throw std::runtime_error("Typed action output shifted at "+std::to_string(i));
    }
    o.self[AutoCommandAccepted]=0;o.self[AutoMeasuredForward]=4;o.typed.self.measurement_seconds=30;
    o.trigger_mask=1U<<AutoSecondary;o.weapon_mask=1;
    encode_typed_observation(o,*packet);
    if(value("self.measured.displacement.fr")!=0.f || value("self.measurement.known").real()!=-1 ||
       value("self.measurement.interval")!=0.f || value("self.requests.accepted.0")!=0.f ||
       value("self.requests.eligible.7").real()!=-1 || typed_request_mask(o)!=0)
        throw std::runtime_error("Impossible historical measurement or secondary alias entered replay");
    for(auto [intent,button]:{std::pair{Intent::Primary,AutoPrimary},std::pair{Intent::Release,AutoRelease},
            std::pair{Intent::Quick,AutoQuick},std::pair{Intent::Secondary,AutoSecondary},
            std::pair{Intent::RightBumper,AutoRightBumper},std::pair{Intent::LeftBumper,AutoLeftBumper},
            std::pair{Intent::BothBumpers,AutoBothBumpers}})
        if(typed_action_requests(AutonomousAction{.weapon=unsigned(intent)})!=(1U<<button))
            throw std::runtime_error("Wrong intent to button alias");
    for(unsigned i=0;i<autonomous_objects;++i) {
        auto &r=o.objects[i];auto &f=o.typed.objects[i];
        r[AutoPresent]=r[AutoFocusEligible]=r[AutoGoalEligible]=1;
        f.valid=f.direction_known=1;f.actor=i<autonomous_actor_rows;
        f.identity=(std::uint64_t(i+1)<<42)|321;
        r[AutoForward]=float(i+1);r[AutoRight]=-float(2*i+1);
    }
    encode_typed_observation(o,*packet);
    for(unsigned i=0;i<autonomous_objects;++i) {
        const auto prefix="object."+std::to_string(i)+".";
        const auto &r=o.objects[i];
        if(value(prefix+"position.fr")!=std::complex<float>{r[AutoForward]/16,r[AutoRight]/16} ||
           value(prefix+"identity.0")!=typed_identity(o.typed.objects[i].identity,0) ||
           value(prefix+"identity.1")!=typed_identity(o.typed.objects[i].identity,1))
            throw std::runtime_error("Wrong position or full-width identity at row "+std::to_string(i));
        const unsigned other=autonomous_objects-1-i;
        out.focus_logits.fill(-5);out.focus_logits[i]=5;out.goal_logits.fill(-5);out.goal_logits[other]=5;
        AutonomousBehavior b;
        const auto action=sample_typed_action(o,out,false,true,autonomous_none,rng,b);
        if(action.focus_index!=i || action.goal_index!=other || b.focus!=i || b.goal!=other)
            throw std::runtime_error("Pointer shifted at "+std::to_string(i));
    }
    o.self[AutoClass]=std::numeric_limits<float>::max();
    o.objects[0][AutoPresent]=0;o.objects[0][AutoForward]=std::numeric_limits<float>::quiet_NaN();
    encode_typed_observation(o,*packet);
    if(value("self.body.class.7").real()!=1 ||
       std::ranges::any_of(std::span(*packet).subspan(typed_self_columns,typed_object_columns),[](auto z){return z!=0.f;}))
        throw std::runtime_error("Unknown category or absent object leaked stale features");
    std::cout<<"Typed I/O crosswalk passed for "<<index.size()<<" columns, "<<typed_requests
             <<" buttons and both pointers across "<<autonomous_objects<<" rows\n";
}
inline void io_contract() {
    using namespace combat_ai;
    schema_round_trip();
    unsigned failures=0;
    const auto check=[&](bool condition,const char *why) {
        if(!condition) {++failures;std::cerr<<"I/O contract: "<<why<<'\n';}
    };
    const auto rejects=[&](auto fn,const char *why) {
        try { fn();check(false,why); } catch(const std::exception &) {}
    };
    auto obs=std::make_unique<AutonomousObservation>();
    auto &o=*obs;
    o.self[AutoLookRateLimit]=4;
    o.trigger_mask=1U<<AutoJump;
    o.weapon_mask=1U<<static_cast<unsigned>(Intent::Rune);
    o.objects[0][AutoPresent]=o.objects[0][AutoFocusEligible]=1;
    o.objects[63][AutoPresent]=o.objects[63][AutoGoalEligible]=1;
    o.objects[12][AutoFocusEligible]=o.objects[12][AutoGoalEligible]=1; // absent despite stale flags
    AutonomousOutput out;
    out.typed_clocked=true;
    out.heads[0]={.4f,-.6f};out.heads[1]={.2f,.7f};out.heads.back()={2,0};
    out.request_logits.fill(4);out.focus_logits.fill(60);out.goal_logits.fill(60);
    out.focus_logits[0]=out.goal_logits[63]=2;
    out.focus_logits.back()=out.goal_logits.back()=-2;
    std::mt19937 rng(734);
    AutonomousBehavior reused;
    for(bool learn:{false,true}) {
        reused.log_probability=42;
        auto same=rng;AutonomousBehavior fresh;
        const auto expected=sample_typed_action(o,out,learn,true,64,same,fresh);
        const auto actual=sample_typed_action(o,out,learn,true,64,rng,reused);
        check(fresh.log_probability==reused.log_probability && fresh.controls==reused.controls &&
              actual.semantic_requests==expected.semantic_requests && rng==same,
              "a previous record changed this decision's probability or random stream");
        if(!learn) {
            check(actual.focus_index==0 && actual.goal_index==63 && actual.semantic_requests==((1U<<AutoJump)|(1U<<16)),
                  "a masked object, request or pointer won Frozen selection");
            check(std::abs(actual.move-std::complex<float>(.2f,.7f)*(std::tanh(std::hypot(.2f,.7f))/std::hypot(.2f,.7f)))<1.e-6f,
                  "forward/right ordering or radial decoding changed");
        }
    }
    AutonomousAction teacher;
    teacher.look={1,-2};teacher.move={.3f,-.4f};teacher.focus_index=0;teacher.goal_index=63;
    teacher.triggers=(1U<<AutoJump)|(1U<<AutoUse);teacher.weapon=static_cast<unsigned>(Intent::Rune);
    typed_teaching_behavior(o,teacher,true,reused);
    check(reused.value==0 && reused.log_probability==0 && !reused.weapon && reused.triggers==(1U<<AutoJump) &&
          reused.semantic_requests==((1U<<AutoJump)|(1U<<16)), "teacher inherited policy metadata or unavailable action");
    check(reused.focus==0 && reused.goal==63 && reused.goal_active==1 &&
          std::abs(decode_typed_body_move({reused.controls[2],reused.controls[3]})-teacher.move)<1.e-6f &&
          std::abs(4*std::tanh(reused.controls[1])+2)<1.e-6f,"teacher controls did not round trip");
    teacher.focus_index=63;teacher.goal_index=12;o.self[AutoLookRateLimit]=0;
    typed_teaching_behavior(o,teacher,true,reused);
    check(reused.focus==autonomous_none && reused.goal==autonomous_none,"teacher labeled a masked or absent object");
    check(!reused.controls[0] && !reused.controls[1],"disabled look became a saturated label");
    check(sample_typed_action(o,out,false,false,12,rng,reused).goal_index==autonomous_none && !reused.goal_active,
          "an absent retained goal survived a nonselection step");
    constexpr float nan=std::numeric_limits<float>::quiet_NaN();
    rejects([&]{(void)decode_typed_body_move({nan,1});},"default decoder accepted a nonfinite component");
    rejects([&]{(void)encode_typed_body_move({1,nan});},"default inverse accepted a nonfinite component");
    out.request_logits[AutoJump]=nan;
    rejects([&]{(void)sample_typed_action(o,out,true,true,64,rng,reused);},"nonfinite request reached sampling");
    auto packet=std::make_unique<TypedPacket>();
    o.self[AutoYaw]=nan;
    rejects([&]{encode_typed_observation(o,*packet);},"nonfinite yaw silently became a valid direction");
    o.self[AutoYaw]=0;
    constexpr float huge=std::numeric_limits<float>::max();
    const auto terrain=typed_terrain(huge,true);
    check(std::isfinite(std::abs(terrain)) && terrain.real()>1 && terrain.imag()>0,"Large finite terrain lost its direction");
    auto &ability=o.typed.self.abilities[0];ability.cost_known=1;ability.capacity=.125f;ability.cost=huge;
    rejects([&]{encode_typed_observation(o,*packet);},"Overflowing cost fraction became a valid zero");
    ability={};
    auto row=std::make_unique<activation_dataset::Record>();
    row->role=1;row->seed=activation_dataset::seed(0);row->observation=o;row->tick=2;
    auto &physical=row->observation;
    physical.self[AutoClass]=1;physical.typed.self.valid=1;
    auto &actor=physical.typed.objects[0];auto &site=physical.typed.objects[63];
    actor.identity=17;actor.valid=actor.actor=1;physical.objects[0][AutoVisible]=1;
    site.identity=21;site.valid=1;
    const auto validate=[&]{activation_dataset::validate(*row,0,1);};
    row->label.focus=0;row->label.goal=63;row->label.goal_active=1;validate();
    physical.self[AutoClass]=2;rejects(validate,"dataset accepted the wrong pilot class");physical.self[AutoClass]=1;
    physical.typed.self.valid=0;rejects(validate,"dataset accepted missing typed self facts");physical.typed.self.valid=1;
    row->tick=200;rejects(validate,"dataset accepted an impossible decision timestamp");row->tick=2;
    site.identity=17;rejects(validate,"dataset accepted a duplicated object lifetime");
    site.identity=0;rejects(validate,"dataset accepted a missing object lifetime");site.identity=21;
    actor.actor=0;rejects(validate,"dataset accepted a scene object in the actor partition");actor.actor=1;
    actor.valid=0;rejects(validate,"dataset accepted an invalid target row");actor.valid=1;
    physical.objects[0][AutoVisible]=0;rejects(validate,"dataset allowed selection of a hidden actor");
    physical.objects[0][AutoVisible]=1;validate();
    row->label.focus=63;rejects(validate,"dataset accepted a goal-only slot as a focus");
    row->label.focus=0;row->label.goal=12;rejects(validate,"dataset accepted an absent goal");
    row->label.goal=63;row->label.semantic_requests=1U<<AutoUse;
    rejects(validate,"dataset accepted a positive label for an unavailable request");
    row->label.semantic_requests=0;row->observation.typed.self.abilities[3].cost=nan;
    rejects(validate,"dataset admitted nonfinite typed facts");
    if(failures)throw std::runtime_error(std::to_string(failures)+" typed input/output failures");
}
} // namespace curved::typed_test
