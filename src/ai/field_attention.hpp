#pragma once
#include "ai/field_facts.hpp"
#include "ai/field_policy.hpp"
#include <stdexcept>

namespace curved::combat_ai::field::attention {
static_assert(autonomous_actor_rows==observed_contact_count && autonomous_actor_rows<32);
using Row=Vec<autonomous_object_values>;

inline unsigned group(float side) {
    return side>0?0:side<0?1:neutral_group;
}
inline float scaled(float x,float scale) { return std::clamp(x/scale,-2.f,2.f); }
inline Vec<2> bearing(float f,float r) {
    const float distance=std::hypot(f,r);
    return distance>.01f?Vec<2>{f/distance,r/distance}:Vec<2>{};
}
inline void location(Vec<48> &x,unsigned start,float f,float r,float scale) {
    const auto b=bearing(f,r);
    x[start]=b[0];x[start+1]=b[1];x[start+2]=scaled(std::hypot(f,r),scale);
}
struct Picture {
    std::array<unsigned,3> count{},visible{};
    Vec<48> x{};
    Picture(const AutonomousObservation &o,const Decision &d,float hp,float hurt) {
        const auto &s=o.self;
        constexpr float pi=std::numbers::pi_v<float>;
        x[unsigned(d.sweep)]=1;
        x[4]=scaled(s[Radius],160);x[5]=scaled(s[LastInner],64);
        x[6]=s[LastArc]/pi;x[7]=s[LastForward];x[8]=s[LastRight];
        x[9]=scaled(s[Admitted],5);x[10]=scaled(s[Confirmed],10);
        x[11]=s[ScanSin];x[12]=s[ScanCos];
        float f=0,r=0,h=0,age=7;
        unsigned nearby=0;
        for(unsigned i=0;i<autonomous_actor_rows;++i) {
            const auto &row=o.objects[i];const auto &facts=o.typed.objects[i];
            if(row[AutoPresent]<=0 || !facts.valid || !facts.actor)continue;
            const auto g=group(row[AutoRelation]);
            ++count[g];
            if(row[AutoVisible]>0) {
                ++visible[g];
                if(g==0 && facts.state_known)
                    x[16]=std::max(x[16],1.f-row[AutoHealthFraction]);
                if(g==0 && facts.direction_known && row[AutoDistance]<64) {
                    ++nearby;f+=row[AutoForward];r+=row[AutoRight];h+=row[ContactHeight];
                }
            } else if(g==1 && facts.direction_known && row[AutoAge]>=1.f && row[AutoAge]<age) {
                // An unfocused moving contact can wait one second for its
                // next sight ray. It has not yet missed a scheduled refresh.
                age=row[AutoAge];location(x,36,row[AutoForward],row[AutoRight],60);
                x[39]=age/6;
            }
        }
        for(unsigned g=0;g<3;++g)x[13+g]=float(count[g])/contact_group_size[g];
        for(unsigned g=0;g<2;++g) {
            x[17+g]=float(count[g]-visible[g])/contact_group_size[g];
            // A lower bound from confirmed sightings. No broad-phase count.
            x[19+g]=float(s[FriendsInView+g]>visible[g]);
        }
        if(d.focus<autonomous_actor_rows && o.typed.objects[d.focus].direction_known) {
            const auto &a=o.objects[d.focus];
            location(x,21,a[AutoForward],a[AutoRight],60);
            x[24]=scaled(a[ContactHeight],24);x[25]=a[AutoRelation];
        }
        if(d.goal<autonomous_objects && o.typed.objects[d.goal].direction_known) {
            const auto &a=o.objects[d.goal];
            location(x,26,a[AutoForward],a[AutoRight],120);
        }
        x[29]=float(d.plan==2);
        if(s[HasEvidence]>0) {
            location(x,30,s[EvidenceForward],s[EvidenceRight],60);
            x[33]=scaled(s[EvidenceHeight],24);x[34]=scaled(s[EvidenceAge],6);x[35]=s[Suspicion];
        }
        if(nearby) {
            location(x,40,f/nearby,r/nearby,40);
            x[43]=scaled(h/nearby,24);
        }
        x[44]=scaled(std::hypot(s[AutoVelocityForward],s[AutoVelocityRight]),8);
        x[45]=hp;x[46]=hurt;x[47]=d.history[1];
    }
};

inline Vec<24> retention_input(const AutonomousObservation &o,unsigned i,const Picture &p) {
    const auto &r=o.objects[i];const auto &facts=o.typed.objects[i];
    const auto g=group(r[AutoRelation]);
    const auto b=facts.direction_known?bearing(r[AutoForward],r[AutoRight]):Vec<2>{};
    const auto alignment=[&](unsigned start) {return b[0]*p.x[start]+b[1]*p.x[start+1];};
    const bool known=facts.state_known;
    const float reach=known?attack_reach(r[AutoReach],facts.capabilities):0.f;
    const float age=r[AutoVisible]>0?0.f:std::clamp(r[AutoAge]/6,0.f,1.f);
    return {float(g==0),float(g==1),float(g==2),float(r[AutoVisible]>0),age,
        scaled(r[AutoDistance],48),known?r[AutoHealthFraction]:1.f,scaled(reach,40),
        float(known && preparing_attack(r)),float(known && r[AutoStateBegin+6]>0),
        float(known && r[AutoStateBegin+10]>0),float(known && r[AutoMountedContact]>0),
        std::min(1.f,r[AcquiredSeconds]/3),alignment(21),alignment(26),alignment(30),
        float(o.self[FriendsInView+g]>p.visible[g]),float(p.count[g]-p.visible[g])/contact_group_size[g],
        p.x[35],p.x[29],p.x[46],std::max(r[InspectedEffects],r[InspectedCover]),
        float(reach>0 && r[AutoDistance]<=reach+1),float(o.self[ScanCos]<0)};
}

inline Vec<32> bearing_input(const Vec<48> &x) {
    // Same local geometry under a change of frame. The scores do not
    // depend on any one direction being close to the angular wrap.
    return {x[11],x[12],x[13],x[14],x[15],x[16],x[17],x[18],x[19],x[20],
        x[23],x[25],x[28],x[29],x[32],x[34],x[35],x[38],x[39],x[42],x[44],x[45],x[46],x[47],
        x[21]*x[30]+x[22]*x[31],float(x[23]>0),float(x[28]>0),float(x[32]>0),float(x[38]>0),
        float(x[42]>0),x[9],x[10]};
}

inline void direct(const Weights &net,const Picture &p,Decision &d) {
    const auto &x=p.x;
    d.attention_input=x;
    d.bearings=net.bearing(bearing_input(x));
    std::array<Vec<2>,9> axes{{{1,0},{x[21],x[22]},{x[26],x[27]},{x[30],x[31]},
        {x[36],x[37]},{x[40],x[41]},{x[22],-x[21]},{-x[22],x[21]},{-x[21],-x[22]}}};
    unsigned best=0;
    bool connected=false;
    for(unsigned i=0;i<axes.size();++i) {
        if(!std::isfinite(d.bearings[i]))throw std::runtime_error("Invalid Field bearing");
        connected|=d.bearings[i]!=0;
        if(d.bearings[i]>d.bearings[best] && (axes[i][0]!=0 || axes[i][1]!=0))best=i;
    }
    d.orientation=connected?best:unsigned(axes.size());
    if(connected)
        for(unsigned i=0;i<axes.size();++i)d.attention_input[4+i]=float(i==best);
    auto &a=d.attention.adjustment;
    a=net.attention(d.attention_input);
    for(float v:a)if(!std::isfinite(v))throw std::runtime_error("Invalid Field attention");
    if(connected) {a[0]=axes[best][0]-1;a[1]=axes[best][1];}
}

inline void choose(const Weights &net,const AutonomousObservation &o,Decision &d,float hp,float hurt) {
    if(d.sweep==Sweep::None)return;
    const Picture p(o,d,hp,hurt);
    direct(net,p,d);
    auto &request=d.attention;
    // One opening per saturated side at most. A negative best bid keeps
    // everyone. Observation order is independent of the physical slot order.
    std::array<unsigned,3> pick{autonomous_none,autonomous_none,autonomous_none};
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &r=o.objects[i];const auto &f=o.typed.objects[i];
        if(!r[AutoPresent] || !f.valid || !f.actor || !f.identity || f.current_focus || f.current_goal ||
           i==d.focus || i==d.goal || i==d.queried || i==d.skill_target)continue;
        const auto g=group(r[AutoRelation]);
        if(p.count[g]!=contact_group_size[g])continue;
        const float bid=net.retention(retention_input(o,i,p))[0];
        if(!std::isfinite(bid))throw std::runtime_error("Invalid Field eviction bid");
        d.eviction_scores[i]=bid;
        const auto prior=pick[g];
        if(bid>0 && (prior==autonomous_none || bid>d.eviction_scores[prior] ||
           (bid==d.eviction_scores[prior] && f.identity<o.typed.objects[prior].identity)))pick[g]=i;
    }
    for(const auto i:pick)if(i!=autonomous_none)request.release_rows|=1U<<i;
}
} // namespace curved::combat_ai::field::attention
