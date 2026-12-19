#pragma once
#include "ai/field_detour.hpp"
#include <numbers>

namespace curved::combat_ai::field::footing {
// Retain a body-relative heading across changes of view. Only a new
// admitted sample can seed the manoeuvre. Static clearance says nothing
// about actors, and every step is still subject to ordinary movement.
enum Slot : unsigned { Effort=detour::Quiet+1, Remaining, Angle, Attempts, Waiting, Quiet };
static_assert(Quiet+1<=std::tuple_size_v<AutonomousMemory>-2);
inline constexpr unsigned patience=60, duration=14;

inline Vec<9> evaluate(const Weights &net,const AutonomousInput &in,const AutonomousOutput &out,
                       const Decision &d,float angle,int sector,bool start) {
    const auto &o=in.observation;
    const auto &s=o.self;
    const auto &m=out.memory;
    const float x=std::cos(angle),y=std::sin(angle);
    const float side=(s[AutoLifeSeedImag]<0?-1.f:1.f)*(std::fmod(m[Attempts],2.f)==0?1.f:-1.f);
    const float known=float(sector>=0);
    const auto near=[&](int delta){return known?s[footing_near+(sector+delta+8)%8]:0.f;};
    const float short_step=near(0),long_step=known?s[footing_far+sector]:0.f;
    const float left=near(-1),right=near(1),retry=float(m[Attempts]>0);
    const float jump=float(bool(o.trigger_mask&(1u<<AutoJump))),wet=float(s[AutoWaterDepth]>.7f);
    const float mounted=s[AutoMounted],ready=float(d.probe_eligible[unsigned(SenseKind::Floor)]);
    const auto limit=[](float v){return std::clamp(v,-5.f,5.f);};
    const auto bid=[&](unsigned j){return limit(out.request_logits[detour::buttons[j]]/12);};
    const float u=limit(out.heads[1].real()),v=limit(out.heads[1].imag());
    const float dot=(x*u+y*v)/std::max(.001f,std::hypot(u,v));
    const float failed=s[AutoAbilityBegin+37];
    const Vec<40> features{
        x,y,side,known,short_step,long_step,left,right,
        dot,std::max(0.f,dot),side*y,retry,failed,s[AutoGrounded],mounted,wet,
        ready,jump,float(start),float(m[Remaining]<5),x*retry,side*y*retry,short_step*dot,long_step*dot,
        jump*start,jump*wet,jump*long_step,mounted*retry,ready*failed,ready*known,s[NoRoute],float(d.plan==2),
        u,v,bid(0),bid(1),bid(2),bid(3),bid(4),1};
    auto b=net.footing(features);
    if(!std::ranges::all_of(b,[](float z){return std::isfinite(z);}))
        throw std::runtime_error("Invalid floor direction estimate");
    return b;
}

inline void adjust(const Weights &net,const AutonomousInput &in,AutonomousOutput &out,Decision &d) {
    const auto &o=in.observation;
    const auto &s=o.self;
    const auto &prior=in.memory;
    auto &m=out.memory;
    const bool stalled=detour::blocked(o);
    m[Quiet]=stalled?0.f:std::min(30.f,prior[Quiet]+1.f);
    m[Attempts]=m[Quiet]>=30?0.f:std::clamp(prior[Attempts],0.f,64.f);
    if(!detour::can_adjust(o,d))return;
    constexpr float pi=std::numbers::pi_v<float>;
    if(prior[Remaining]>0) {
        m[Remaining]=std::clamp(prior[Remaining]-1.f,0.f,float(duration-2));
        m[Angle]=std::remainder(prior[Angle]-s[AutoMeasuredYaw],2*pi);
        d.footing_bids=evaluate(net,in,out,d,m[Angle],-1,false);
    } else if(prior[Waiting] && s[footing_sample] && stalled) {
        float score=0;
        for(int j=0;j<8;++j) {
            const float angle=j*pi/4;
            const auto prediction=evaluate(net,in,out,d,angle,j,true);
            if(prediction[1]>score) {
                score=prediction[1];
                m[Angle]=angle;
                d.footing_bids=prediction;
            }
        }
        if(score<=0)return;
        m[Remaining]=float(duration-1);
        m[Attempts]=1.f+std::fmod(m[Attempts],32.f);
    } else {
        m[Effort]=stalled?std::min(float(patience),prior[Effort]+1.f):std::max(0.f,prior[Effort]-2.f);
        if(m[Effort]<patience || !d.probe_eligible[unsigned(SenseKind::Floor)])return;
        m[Effort]=0;
        d.footing_bids=evaluate(net,in,out,d,0,-1,false);
        if(d.footing_bids[0]>0) {
            d.probe=SenseKind::Floor;
            d.queried=autonomous_none;
            d.requested_footing=true;
            m[Waiting]=1;
        }
        return;
    }
    d.steered=true;
    const auto &b=d.footing_bids;
    out.heads[1]+=std::complex<float>(b[2],b[3]);
    for(unsigned j=0;j<detour::buttons.size();++j)
        out.request_logits[detour::buttons[j]]+=12*b[4+j];
}
} // namespace curved::combat_ai::field::footing
