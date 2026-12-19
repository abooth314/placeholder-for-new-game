#pragma once
#include "ai/field_team.hpp"

namespace curved::combat_ai::field::team {
// All vectors refer to the pilot's own tangent frame. These summaries are
// estimates used as features. The simulation still owns cover, range and
// collision. Last-seen rows can influence urgency but no aiming direction.
struct Bearing {
    float forward=0,right=0;
    Bearing scaled(float scale) const { return {scale*forward,scale*right}; }
    Bearing side() const { return {-right,forward}; }
    Bearing bounded() const { return scaled(1.f/std::max(1.f,std::hypot(forward,right))); }
    void add(Bearing b) {forward+=b.forward;right+=b.right;}
};
inline Bearing relative(const Row &r) {
    return Bearing{r[AutoForward],r[AutoRight]}.bounded();
}
struct Formation {
    Bearing threat{},front{},center{},nearest{},hard{},soft{},backs{},crossing{};
    float contacts=0,friends=0,armed=0,recent=0,recent_near=0,pressure=0,attention=0;
    float closest=1000,spacing=1000,front_count=0,foe_count=0;

    bool active() const { return armed>0 && (friends>0 || contacts>1); }
};
inline Formation formation(const AutonomousObservation &o) {
    Formation g;
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &r=o.objects[i];
        const auto &facts=o.typed.objects[i];
        if(r[AutoPresent]<=0 || !r[AutoRelation] || !facts.direction_known)continue;
        const float d=r[AutoDistance];
        if(r[AutoVisible]<=0) {
            if(r[AutoRelation]<0 && r[AutoAge]>=0 && r[AutoAge]<1.f) {
                g.recent+=1.f-r[AutoAge];
                g.recent_near+=unit((12.f-d)/6)*(1.f-r[AutoAge]);
            }
            continue;
        }
        const auto dir=relative(r);
        const float reach=facts.state_known?attack_reach(r[AutoReach],facts.capabilities):0;
        if(r[AutoRelation]>0) {
            ++g.friends;
            g.center.add(dir.scaled(unit((d-2.f)/8)));
            if(d<g.spacing) {g.spacing=d;g.nearest=dir;}
            if(reach>0 && reach<=5) {
                g.hard.add(dir);
                if(d<8)++g.front_count;
            } else if(reach>5)g.soft.add(dir);
            continue;
        }
        ++g.contacts;
        if(reach<=0)continue;
        ++g.armed;
        const float watching=unit(-2.f*(dir.forward*std::cos(r[AutoFacingYaw])+
                                                   dir.right*std::sin(r[AutoFacingYaw]))-.65f);
        const float near=unit((10-d)/6);
        const float aimed=unit((reach+4-d)/4)*watching;
        g.pressure+=near;
        g.attention+=aimed;
        if(d<g.closest) {g.closest=d;g.threat=dir;}
        if(reach<=5) {
            g.front.add(dir.scaled(near));
            if(d<8)++g.foe_count;
        } else g.backs.add(dir);
        if(aimed>0)g.crossing.add(dir.side().scaled(aimed));
    }
    return g;
}

// The three recurrent layers occupy 96 floats. These four channels retain
// the pilot's own last plan, elapsed time and a decaying estimate of pressure.
// No handles, geometry, carried action or pointer are stored here.
enum PlanState : unsigned { Engaged=96, Traveling, Duration, Pressure };
static_assert(Pressure+1<=std::tuple_size_v<AutonomousMemory>-2);
inline void remember_plan(const Formation &g,unsigned plan,const AutonomousMemory &prior,AutonomousMemory &next) {
    next[Engaged]=yes(plan==1);
    next[Traveling]=yes(plan==2);
    const bool same=prior[Engaged]==next[Engaged] && prior[Traveling]==next[Traveling];
    next[Duration]=unit((same?prior[Duration]:0.f)+.1f);
    next[Pressure]=std::max(unit(g.armed*.25f),.88f*unit(prior[Pressure]));
}

inline Vec<32> commitment(const Formation &g,const AutonomousObservation &o,const AutonomousMemory &last,
                          const Decision &d) {
    const auto &p=d.planning;
    const auto &s=o.self;
    const float engage=unit(last[Engaged]), travel=unit(last[Traveling]);
    const float age=unit(last[Duration]);
    const float near=unit(g.pressure*.5f),lately=unit((g.contacts+g.recent)*.25f);
    const float crowd=yes(g.contacts+g.recent>1.25f || last[Pressure]>.30f);
    const float watched=unit(g.attention*.5f);
    return {1,engage,travel,age,                                                      // 0
        engage*(1-age),travel*(1-age),unit(last[Pressure]),lately,                     // 4
        unit(g.recent*.5f),unit(g.recent_near*.5f),crowd,near,                         // 8
        watched,yes(g.foe_count>g.front_count),yes(g.front_count>0),p[3],               // 12
        yes(p[1]<1),yes(p[2]<.4f),p[32],p[27],                                         // 16
        p[10],p[11],p[8],yes(p[35]<.125f),                                             // 20
        p[23],p[24],p[21],p[22],                                                       // 24
        d.history[1],s[GoalReady],yes(s[AutoDraw]>0),yes(p[12]<.4f)};                   // 28
}

inline Vec<32> opportunity(const Formation &g,const Row &r,const Vec<32> &x,const Vec<24> &c,
                           float sneak,float low) {
    const float in_range=c[11], exposed=1-c[1], wounded=c[12];
    const auto dir=relative(r);
    const float turned=unit(dir.forward*std::cos(r[AutoFacingYaw])+dir.right*std::sin(r[AutoFacingYaw])+.25f);
    const float close=yes(r[AutoDistance]<6),busy=x[31],short_range=yes(x[25]>0 && x[25]<.22f);
    return {wounded,c[13],x[26],x[27],                                                        // 0
        x[28],x[29],x[30],busy,                                                               // 4
        c[2],c[0],exposed,turned,                                                             // 8
        x[15],in_range,close,c[9],                                                            // 12
        sneak*exposed,sneak*turned,sneak*x[26],sneak*x[27],                                      // 16
        sneak*x[28],sneak*close,sneak*short_range,sneak*x[15],                                  // 20
        low*in_range,low*wounded,(1-sneak)*in_range,yes(g.closest<4)*close,                    // 24
        c[2]*wounded,c[0]*short_range,busy*in_range,wounded*in_range};                           // 28
}
inline void spacing(const Formation &g,const AutonomousObservation &o,const Row &target,
                    const AutonomousMemory &last,Decision &d) {
    const auto &f=d.fighting;
    const float stealth=f[17],patient=f[10],low=unit(1.2f-2*f[7]);
    const float far=yes(target[AutoDistance]>6),close=1-far;
    const float near=unit((10-g.closest)/7),engaged=yes(g.closest<4);
    const float crowded=unit(g.pressure*.5f),watched=unit(g.attention*.5f);
    const float isolated=yes(g.foe_count>g.front_count), supported=yes(g.front_count>0);
    const float frontal=unit(-f[21]),flank=f[22];
    const auto facing=relative(target);
    const auto contact=g.threat.scaled(near), enemy=g.front.bounded(),ally=g.hard.bounded();
    const auto ranged=g.soft.bounded(), center=g.center.bounded(),back=g.backs.bounded();
    const auto side=facing.side();
    const auto crowded_friend=g.nearest.scaled(unit((4-g.spacing)/3));
    const std::array<Bearing,32> vectors{
        contact,enemy,ally,center,                                                         // 0
        crowded_friend,ranged,back,g.crossing.bounded(),                                    // 4
        contact.scaled(low),enemy.scaled(isolated),ally.scaled(isolated),ranged.scaled(near), // 8
        facing,side,facing.scaled(far),side.scaled(far),                                    // 12
        facing.scaled(stealth),side.scaled(stealth),enemy.scaled(stealth),back.scaled(stealth), // 16
        side.scaled(stealth*flank),side.scaled(stealth*frontal),                             // 20
        contact.scaled(stealth),crowded_friend.scaled(stealth),                              // 22
        contact.scaled(patient),facing.scaled(patient),ranged.scaled(patient),               // 24
        ally.scaled(patient),g.threat.side().scaled(near*d.pressure[48]),                     // 27
        g.threat.side().scaled(near*d.pressure[49]),enemy.scaled(watched),center.scaled(low)  // 29
    };
    for(unsigned k=0;k<vectors.size();++k) {
        d.formation[2*k]=vectors[k].forward;
        d.formation[2*k+1]=vectors[k].right;
    }
    d.posture={1,near,crowded,watched,                                                     // 0
        isolated,supported,engaged,low,                                                      // 4
        stealth,stealth*frontal,stealth*close,stealth*far,                                    // 8
        patient,patient*near,low*near,yes(f[8]<.3f),                                        // 12
        f[16],f[15],frontal,flank,                                                          // 16
        yes(f[0]<.96f),yes(f[0]>1.2f),f[12],f[13],                                         // 20
        f[18],f[35],d.planning[6],yes(o.self[CamouflageRemaining]>0),                        // 24
        unit(last[Engaged]),unit(last[Traveling]),unit(last[Pressure]),unit(last[Duration])}; // 28
}
} // namespace curved::combat_ai::field::team
