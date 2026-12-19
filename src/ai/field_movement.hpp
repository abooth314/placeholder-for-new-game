#pragma once
#include "ai/field_team.hpp"
#include "ai/typed_policy.hpp"

namespace curved::combat_ai::field::team {
// Preserve the distinction between an unguarded practice target, a moving
// opponent and an ally. All signs are local to the pilot's current facing.
inline Vec<32> pursuit(const Decision &d) {
    const auto &f=d.fighting;
    const auto &m=d.maneuver;
    const auto &p=d.planning;
    const float armed=m[0],departing=m[10],distant=m[3];
    const float chase=departing*distant;
    const float plenty=yes(f[8]>.30f);
    const float team=m[20];
    const float last=team*yes(f[19]<=.25f);
    const float open=yes(f[45]>.34f);
    const float drawing=f[12];
    const float aligned=yes(f[4]>.72f);
    const float chaseable=chase*plenty*aligned;
    const float friend_far=f[10]*yes(f[0]>.88f);
    return {departing,chase,chaseable,chase*drawing,                                 // 0
        distant*drawing,chase*open,chase*last,last*distant,                            // 4
        chase*team,team*distant*aligned,team*open,armed*open,                         // 8
        team*yes(f[0]>.82f),team*yes(f[0]>.97f),team*yes(f[0]>1.2f),team*yes(f[0]>1.8f),
        armed*aligned*plenty*yes(f[0]>.85f),armed*yes(f[0]>.92f),armed*yes(f[0]>1.1f),
        armed*yes(f[0]>1.32f),                                                        // 16
        team*yes(p[29]==0),team*yes(p[30]>0),team*p[6],team*(1.f-p[6]),               // 20
        team*open*d.pressure[48],team*open*d.pressure[49],                             // 24
        friend_far,friend_far*aligned*plenty,                                          // 26
        distant*yes(f[4]<0),armed*yes(f[7]<.3f),last*open,armed*yes(f[9]<.22f)};       // 28
}

// Velocity inputs are separated into three groups so either side of the
// relative motion can be withheld independently in the range experiments.
inline Vec<24> trajectory(const AutonomousObservation &o,const Decision &d) {
    const auto &x=d.tracking;
    const float distance=unit(x[5]),near=unit(4*x[6]);
    const float f=o.self[AutoVelocityForward]/8,r=o.self[AutoVelocityRight]/8,u=o.self[AutoVelocityUp]/8;
    const float lateral=x[8]*x[2]-x[7]*x[1],approach=x[7]*x[2]+x[8]*x[1];
    const float moving=r*x[2]-f*x[1],speed=f*x[2]+r*x[1];
    const float height=std::clamp(x[3],-1.f,1.f);
    return {lateral,approach,x[9],lateral*distance,lateral*near,lateral*approach,
            approach*distance,approach*height,                                             // 0..7 target
            moving,speed,u,moving*distance,moving*near,moving*speed,
            speed*distance,speed*height,                                                   // 8..15 self
            height,height*distance,height*height,near,near*near,distance,distance*distance,
            x[1]};                                                                        // 16..23 geometry
}

// Give the look head a copy of the movement being proposed on this
// decision. The previous physical velocity can still point left when
// the pilot has already chosen to step right. All quantities come from
// the current observation or the policy itself, before any action runs.
inline Vec<32> stabilization(const AutonomousObservation &o,const Decision &d,
                             std::complex<float> movement) {
    TypedControlOptions options{};
    options.body_idle_radius=idle_radius;
    const auto stick=decode_typed_body_move(movement,options);
    const auto &s=o.self;
    const float v=unit(s[AutoEffectiveSideSpeed]);
    const float u=unit(s[AutoEffectiveForwardSpeed]+s[AutoBaseWalkSpeed]);
    const float sn=d.tracking[1],cs=d.tracking[2];
    const float move=stick.imag()*v*cs-stick.real()*u*sn;
    const float along=stick.real()*u*cs+stick.imag()*v*sn;
    const float last=s[AutoLastMoveRight]*v*cs-s[AutoLastMoveForward]*u*sn;
    const float measured=std::clamp(s[AutoMeasuredRight]*cs-s[AutoMeasuredForward]*sn,-1.f,1.f);
    const float speed=d.trajectory[8],forward=d.trajectory[9];
    const float distance=unit(d.tracking[5]),near=unit(4*d.tracking[6]);
    const float reverse=yes(speed*move<0),turn=yes(last*move<0);
    const float motion=unit(4*std::abs(speed)),drawing=d.fighting[12];
    const float change=unit(2*std::abs(last-move));
    return {move,last,measured,speed,                                                   // 0
            move*distance,move*near,move*forward,move*along,                           // 4
            move*reverse,speed*reverse,move*turn,last*turn,                            // 8
            move*motion,speed*change,move*change,move*v,                               // 12
            move*drawing,speed*drawing,move*d.fighting[13],speed*d.fighting[13],       // 16
            along,forward,d.trajectory[10],along*distance,                             // 20
            along*d.tracking[3],forward*d.tracking[3],move*sn,speed*sn,                // 24
            std::abs(move),std::abs(speed),measured*distance,last*distance};           // 28
}

inline Vec<32> adaptation(const Row &a,const Decision &d,bool known) {
    if(!known || !a[AutoVisible] || a[Tracked]<=0)return {};
    const auto &t=d.tracking;
    const float lateral=d.trajectory[0],forward=d.trajectory[1];
    const float distance=unit(t[5]),speed=unit(a[MeanSpeed]/8);
    const float side=(a[MeanRight]*t[2]-a[MeanForward]*t[1])/8.f;
    const float drift=std::hypot(a[MeanForward],a[MeanRight])/8.f;
    const float variation=a[Variability];
    const float scatter=unit((speed-drift)/std::max(.12f,speed));
    const float turning=unit(1.f-a[SinceTurn]*1.33f);
    const float multiple=unit(2.6f*(variation-.63f));
    const float quick=unit(5.f*(speed-.53f));
    const float age=unit(a[Tracked]);
    const float later=unit(2.f*(a[SinceTurn]-.15f));
    return {lateral*variation,lateral*scatter,lateral*multiple,lateral*turning,            // 0
        side*variation,side*scatter,side*multiple,side*turning,                             // 4
        lateral*multiple*later,lateral*multiple*distance,lateral*quick,lateral*age,          // 8
        forward*variation,forward*scatter,forward*multiple,forward*turning,                 // 12
        variation,scatter,multiple,turning,                                                 // 16
        multiple*distance,multiple*yes(t[5]>.30f),multiple*yes(t[5]<.28f),multiple*later,   // 20
        quick,quick*distance,quick*d.fighting[12],quick*yes(t[5]<.35f),                     // 24
        speed,speed*distance,speed*yes(t[5]>.8f),speed*d.fighting[12]};                     // 28
}

inline Vec<32> navigation(const AutonomousObservation &o,const Decision &d) {
    const auto &p=d.planning;
    const auto &x=d.traveling;
    const float active=x[0],current=p[10],ready=o.self[GoalReady];
    const float changed=active*(1-current);
    const float locked=changed*(1-ready);
    const float route=yes(o.trigger_mask&(1u<<AutoFollowRoute));
    const float walking=active*(1-x[7])*(1-x[9]);
    const float absent=walking*(1-route);
    const float diff=walking*locked;
    const float near=active*yes(x[25]<1.2f);
    const float site=p[6]*active,pressure=yes(p[29]>0);
    const float wait=walking*changed;
    return {absent*x[5],absent*x[4],diff*x[5],diff*x[4],                                  // 0
        wait*x[5],wait*x[4],walking*x[5],walking*x[4],                                     // 4
        diff*route,absent,changed,locked,                                                   // 8
        site,site*walking,site*walking*yes(x[12]>.26f),site*yes(x[1]>.2f),                // 12
        near,near*x[7],near*x[16],near*yes(x[11]>.12f),                                    // 16
        site*pressure,site*p[8],site*p[11],site*yes(p[21]==0),                            // 20
        walking*x[13],walking*x[22],walking*x[23],walking*x[24],                           // 24
        (1-active)*x[26],(1-active)*x[26]*yes(x[27]>.25f),                                // 28
        (1-active)*x[26]*std::cos(x[28]),(1-active)*x[26]*std::sin(x[28])};
}

inline Vec<24> strategy(const AutonomousObservation &o,const Vec<36> &p) {
    const auto &s=o.self;
    const float group=p[6]*yes(p[13]>.25f || p[14]>0);
    const float ours=s[AutoContextBegin+2],theirs=s[AutoContextBegin+3];
    const float remaining=s[AutoContextBegin+4];
    const float late=yes(remaining>0 && remaining<12);
    const float ally=yes(p[21]>0),enemy=yes(p[22]>0);
    const float covered=yes(p[30]>=p[29]),clear=yes(p[29]==0);
    const float free=yes(p[20]>.25f);
    const float use=p[11],committed=p[10];
    const float close=yes(p[35]<.22f);
    return {group*yes(ours<theirs),group*yes(ours>theirs),group*late,group*late*yes(ours<=theirs),
        group*ally,group*enemy,group*(1-ally)*(1-enemy),group*covered,                      // 4
        group*free,group*clear,group*free*close,group*clear*committed,                      // 8
        group*use*covered,group*use*yes(p[17]==0),group*use*(1-enemy),group*use*p[23],     // 12
        group*yes(p[31]>.35f),group*yes(p[35]<p[20]),group*p[8],group*p[25],              // 16
        group*yes(p[26]>0),group*yes(p[26]>.25f),group*yes(p[14]>.65f),group*s[GoalReady]};
}
} // namespace curved::combat_ai::field::team
