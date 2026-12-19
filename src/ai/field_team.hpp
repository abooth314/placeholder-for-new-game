#pragma once
#include "ai/field_facts.hpp"
#include "ai/field_policy.hpp"

// Bounded features for the outcome-trained connections. Everything here is
// a function of the current pilot's measurement, its clock or its own policy.
// Distances between contacts are local tangent estimates. Facing is visible
// orientation, never a teammate's current decision or an enemy's real target.
namespace curved::combat_ai::field {
namespace team {
using Row=Vec<autonomous_object_values>;
inline float yes(bool value) { return value?1.f:0.f; }
inline float unit(float value) { return std::clamp(value,0.f,1.f); }
inline Vec<24> coordination(const AutonomousObservation &o,unsigned index,const Vec<32> &x,
                            float allies,float foes) {
    const auto &a=o.objects[index];
    const bool actor=index<autonomous_actor_rows;
    float backing=0,opposition=0,attention=0,closest=32,enemy_aim=0,pressure=0;
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &r=o.objects[i];const auto &known=o.typed.objects[i];
        if(i==index || r[AutoPresent]<=0 || r[AutoVisible]<=0 || !known.direction_known ||
           !known.state_known || !r[AutoRelation])continue;
        const float dx=a[AutoForward]-r[AutoForward],dz=a[AutoRight]-r[AutoRight];
        const float range=std::sqrt(dx*dx+dz*dz);
        const float usable=attack_reach(r[AutoReach],known.capabilities);
        const float cone=(dx*std::cos(r[AutoFacingYaw])+dz*std::sin(r[AutoFacingYaw]))/std::max(.25f,range);
        const float toward=unit((cone-.8f)*5.f)*unit((usable+3.f-range)/3.f);
        if(r[AutoRelation]>0) {
            backing+=yes(range<7);
            attention+=toward;
            closest=std::min(closest,range);
        } else {
            opposition+=yes(range<7);
            enemy_aim+=toward;
            pressure+=yes(range<5 && preparing_attack(r));
        }
    }
    const float distance=x[4]*32, hp=x[3];
    const float effective=unit(hp*x[24]);
    const float many=yes(foes>.25f || allies>0);
    return {unit(backing*.5f),unit(opposition*.5f),unit(attention*.5f),unit(enemy_aim*.5f),
        unit(closest/16),unit(pressure*.5f),allies,foes,
        x[15],unit(distance/24),unit(1.f-x[6]),yes(x[6]<=1.1f),
        many*(1.f-effective),many*yes(effective<.25f),many*x[26],many*x[27],
        many*x[28],many*x[29],many*x[30],many*x[31],
        yes(!actor && x[7] && x[12]),yes(!actor && x[7] && x[2]),yes(!actor && x[7] && x[1]),x[14]};
}

// One row for the selected public goal, scored against the contact. The
// planner's no-contact and no-goal masks still apply after this projection.
inline Vec<32> tactics(const Vec<36> &p) {
    const float site=p[6],dist=32*p[35],near=32*p[20];
    const float allies=p[14],foes=p[13];
    const float formation=yes(allies>0 || foes>.25f);
    const float group=site*formation;
    return {site,group,group*p[10],group*p[11],
        group*yes(dist<4),group*yes(dist<10),group*yes(near>8),group*yes(near>16),
        site*p[23]*p[8],site*p[24],site*p[8],site*p[25],
        group*p[21],group*p[22],group*(p[21]-p[22]),group*yes(p[21]==0),
        group*p[29],group*p[30],group*unit(p[31]*2),group*p[17],
        group*yes(dist<near),group*yes(foes<=.25f),group*yes(foes>allies),group*p[12],
        site*yes(allies>=.75f),site*yes(allies>0 && allies<.75f),site*p[3],site*p[27],
        site*yes(p[26]>0),site*yes(p[26]>.25f),p[7],p[10]};
}

inline Vec<64> maneuver(const Row &a,const Decision &diag,float reach,bool ready) {
    const auto &f=diag.fighting;
    const auto &p=diag.planning;
    const auto &r=diag.pressure;
    const float d=a[AutoDistance],effective=24*f[42];
    const float enemy=r[52],ranged=r[53],melee=enemy-ranged;
    const float distant=enemy*yes(d>reach+.25f);
    const float near=enemy*yes(d<3.5f), mid=enemy*yes(d>=3.5f && d<10.f);
    const float far=enemy*yes(d>=10.f);
    const float open=enemy*yes(d>effective+1.f);
    const float close=enemy*yes(d<effective+1.f);
    const float friends=f[20],foes=f[19];
    const float group=enemy*yes(foes>.25f || friends>0);
    const float single=enemy-group;
    const float threat=close*f[16];
    const float fleeing=enemy*yes(f[44]<-.16f);
    const float blade=yes(reach<5);
    const float low=unit(1.3f-2*f[7]);
    const float hurt=unit(1.3f-2*f[11]);
    const float left=std::clamp(f[25],-1.f,1.f);
    const float aligned=yes(f[4]>.82f);
    return {enemy,melee,ranged,distant,                                       // 0
        near,mid,far,open,                                                     // 4
        close,threat,fleeing,enemy*aligned,                                    // 8
        near*melee,mid*melee,far*melee,distant*melee,                          // 12
        near*ranged,mid*ranged,far*ranged,distant*ranged,                     // 16
        group,single,group*near,group*distant,                                 // 20
        group*yes(p[29]>p[30]),group*yes(p[29]<p[30]),group*low,group*hurt,   // 24
        enemy*f[43],enemy*low,enemy*hurt,enemy*yes(f[21]<-.65f),              // 28
        enemy*f[44],enemy*left,enemy*yes(f[8]>.45f),enemy*yes(f[8]<.22f),    // 32
        enemy*yes(ready),near*yes(ready),enemy*f[16],enemy*f[15],             // 36
        enemy*r[48],enemy*r[49],single*r[50],single*r[51],                    // 40
        group*r[48],group*r[49],ranged*yes(a[AutoWeaponKind]==float(WeaponStyle::Bow)),
        ranged*yes(a[AutoWeaponKind]==float(WeaponStyle::Staff)),              // 44
        distant*aligned,near*aligned,enemy*f[3],group*f[46],                   // 48
        group*p[29],group*p[30],group*p[6],group*yes(p[20]<.17f),             // 52
        f[10],f[10]*unit(1.f-f[11]),f[10]*yes(d>reach),f[10]*yes(d<5),       // 56
        blade*distant*f[3],blade*distant*f[4],enemy*f[12],fleeing*distant};    // 60
}

inline Vec<16> utility(const Vec<64> &x,const Vec<36> &p) {
    const float team=yes(p[13]>.25f || p[14]>0);
    return {team,team*x[1],team*x[2],x[3],team*x[24],team*x[23],p[13],p[14],
        team*yes(x[4]>.8f),team*yes(x[4]<.3f),team*x[16],team*p[6],
        x[1]*yes(p[26]>0),x[1]*yes(p[26]>.25f),x[1]*x[11],x[2]*(1.f-x[6])};
}
} // namespace team
} // namespace curved::combat_ai::field
