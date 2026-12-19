#pragma once
#include "ai/field_team.hpp"
#include "sim/limits.hpp"

namespace curved::combat_ai::field {
// A policy holds its look rate over several simulation ticks. A shot
// released at the first tick experiences just one turn increment. Let
// the bank learn a separate rate correction for that particular decision.
// The actuator still determines whether a projectile actually leaves.
inline void release_aim(const Weights &net,const AutonomousObservation &o,
                        AutonomousOutput &out,Decision &d) {
    if(d.plan!=1 || d.skill!=ordinary || d.focus>=autonomous_actor_rows ||
       !o.objects[d.focus][AutoVisible] || !(o.trigger_mask&(1u<<AutoRelease)))return;
    const float phase=o.self[AutoAbilityBegin+25];
    if(phase!=float(WeaponPhase::Draw) && phase!=float(WeaponPhase::Charge))return;
    const bool quick=o.self[quick_cast]>0;
    if(quick ? o.self[quick_remaining]>float(limits::step)+1.e-6f : out.request_logits[AutoRelease]<=0)return;
    d.release_window=true;
    const auto &x=d.tracking;
    const auto &u=d.trajectory;
    const auto &m=d.stabilize;
    const auto &a=d.adaptation;
    const auto &look=out.heads[0];
    const float range=std::clamp(x[5],0.f,2.f);
    const float near=team::unit(4*x[6]);
    const float clock=team::unit(o.self[AutoDraw]);
    const float height=std::sin(x[3]);
    const float yaw=std::tanh(look.real()),pitch=std::tanh(look.imag());
    const float lateral=u[0],forward=u[1],move=m[0],along=m[20];
    // Fixed groups for controlled disconnections in the native range.
    d.release={
        x[1],height,x[10],range,near,yaw,pitch,clock,                             // 0 geometry and command
        range*range,near*near,range*height,clock*range,clock*height,
        float(quick),x[1]*clock,clock*clock,
        move,along,u[8],u[9],u[10],m[1],m[2],m[8],                                // 16 pilot motion
        move*range,move*near,move*clock,along*height,along*range,u[8]*clock,
        u[9]*range,u[9]*height,
        lateral,forward,u[2],u[3],u[4],u[5],u[6],u[7],                            // 32 contact motion
        lateral*clock,forward*clock,lateral*height,u[2]*range,forward*near,
        lateral*range*range,forward*range*range,lateral*near*near,
        a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],                                 // 48 contact history
        a[8],a[9],a[10],a[11],a[12],a[13],a[14],a[15]};
    const auto change=net.release(d.release);
    out.heads[0]+=std::complex<float>(change[0],change[1]);
}
} // namespace curved::combat_ai::field
