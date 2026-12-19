#pragma once
#include "ai/field_formation.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::combat_ai::field::detour {
// Short proprioceptive history for long deployments. A valid request can
// result in no displacement against a body, a cliff or a bank. Retain the
// evidence across a few decisions, including the start of a successful step.
// The readout learns the button bids and both signed motion corrections.
enum Slot : unsigned { Effort=team::Pressure+1, Remaining, Attempts, Quiet };
static_assert(Quiet+1<=std::tuple_size_v<AutonomousMemory>-2);
inline constexpr std::array buttons{AutoJump,AutoFollowRoute,AutoMount,AutoDismount,AutoSprint};
// At 10 decisions/s, allow a short queue to clear before intervening.
inline constexpr unsigned patience=32;

inline bool blocked(const AutonomousObservation &o) {
    const auto &s=o.self;
    const bool moving=std::hypot(s[AutoLastMoveForward],s[AutoLastMoveRight])>.42f ||
                      (o.typed.self.requested&(1u<<AutoFollowRoute));
    const float distance=std::hypot(s[AutoMeasuredForward],s[AutoMeasuredRight]);
    return moving && s[AutoCommandAccepted] && distance<.045f &&
           std::abs(s[AutoMeasuredUp])<.12f && !s[AutoAbilityBegin+38];
}
inline bool flag_trip(const Decision &d) {
    return d.patrol_active || (d.relay[10]>0 && d.relay[21]>0);
}
inline bool can_adjust(const AutonomousObservation &o,const Decision &d) {
    const auto &s=o.self;
    // Never mistake a cast, using a flag or an intentional stop to attack
    // at close quarters for a failed walking command.
    return (s[GateOpen] || flag_trip(d)) && !s[AutoDisabled] && !s[AutoMountCasting] &&
                         d.skill==ordinary && !s[AutoWindup] && !(o.trigger_mask&(1u<<AutoRelease)) &&
                         ((d.plan==2 && !d.planning[11] && d.planning[35]>.19f) ||
                          (d.plan==1 && d.planning[2]>.125f && d.planning[1]>1.04f));
}
inline bool observe(const AutonomousInput &in,AutonomousOutput &out,const Decision &d) {
    const auto &o=in.observation;
    const auto &prior=in.memory;
    auto &m=out.memory;
    const bool stalled=blocked(o),available=can_adjust(o,d);
    m[Quiet]=stalled?0.f:std::min(30.f,prior[Quiet]+1.f);
    m[Attempts]=m[Quiet]>=30?0.f:std::clamp(prior[Attempts],0.f,64.f);
    if(!available)return false;
    if(prior[Remaining]>0) {
        m[Remaining]=std::clamp(prior[Remaining]-1.f,0.f,7.f);
        return true;
    }
    m[Effort]=stalled?std::min(float(patience),prior[Effort]+1.f):std::max(0.f,prior[Effort]-2.f);
    if(m[Effort]<patience)return false;
    m[Effort]=0;
    m[Remaining]=7;
    m[Attempts]=1.f+std::fmod(m[Attempts],32.f);
    return true;
}

inline Vec<48> features(const AutonomousInput &in,const AutonomousOutput &out,const Decision &d) {
    const auto &o=in.observation;
    const auto &s=o.self;
    const auto &m=out.memory;
    const float first=float(m[Attempts]<=1),late=float(m[Remaining]<4);
    const float side=(s[AutoLifeSeedImag]<0?-1.f:1.f)*(std::fmod(m[Attempts],2.f)==0?-1.f:1.f);
    const float ground=s[AutoGrounded],wet=float(s[AutoWaterDepth]>.7f),mounted=s[AutoMounted];
    const float open=s[AutoTerrainBegin+1],support=float(o.typed.self.support[0]),lost=s[NoFloor];
    const float jumping=float(bool(o.trigger_mask&(1u<<AutoJump))),travel=float(d.plan==2);
    const float failure=s[AutoAbilityBegin+37],near=1.f-d.planning[20];
    const float start=float(m[Remaining]>=6),ready=float(d.probe_eligible[unsigned(SenseKind::Floor)]);
    const auto limit=[](float v){return std::clamp(v,-4.f,4.f);};
    const auto bid=[&](unsigned i){return limit(out.request_logits[buttons[i]]/12);};
    return {limit(out.heads[1].real()),limit(out.heads[1].imag()),bid(0),bid(1),bid(2),bid(3),bid(4),ready,
            side,first,late,start,mounted,wet,ground,jumping,
            open,support,lost,failure,travel,near,s[AutoLifeSeedReal],s[AutoLifeSeedImag],
            side*first,side*late,side*wet,side*lost,side*open,side*failure,side*travel,side*near,
            jumping*start,jumping*open,jumping*wet,jumping*lost,mounted*first,ground*lost,wet*late,open*late,
            ready*start,ready*lost,ready*open,ready*wet,ready*failure,travel*failure,s[NoRoute],1};
}

inline void adjust(const Weights &net,const AutonomousInput &in,AutonomousOutput &out,Decision &d) {
    if(!observe(in,out,d))return;
    d.detour=features(in,out,d);
    const auto &b=d.detour_bids=net.detour(d.detour);
    if(!std::ranges::all_of(b,[](float v){return std::isfinite(v);}))
        throw std::runtime_error("Invalid motion correction");
    out.heads[1]+=std::complex<float>(b[0],b[1]);
    for(unsigned j=0;j<buttons.size();++j)out.request_logits[buttons[j]]+=12*b[2+j];
    if(d.probe_eligible[unsigned(SenseKind::Floor)] && b[7]>0) {
        d.probe=SenseKind::Floor;
        d.queried=autonomous_none;
    }
}
} // namespace curved::combat_ai::field::detour
