#pragma once
#include "lab.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <cstdlib>

namespace curved::field_lab {
// Observer only. Reconstruct launch velocity from the arc or geodesic. The
// closest sample is a 30 Hz measurement against the original focus at
// chest height. The engine's swept contact remains the authoritative hit.
struct ArrowTrace {
    double speed=0,full=0,gravity=0,loft=0,pitch=0,offset=0,draw=0,charge=0,clock=0;
    double own_side=0,own_forward=0,own_up=0,side=0,radial=0,vertical=0,closest=-1,miss_side=0,miss_up=0,when=0;
    unsigned samples=0;
    bool visible=false;
    void start(const World &w,const Projectile &p,const Actor &a,const Actor &b) {
        const bool bolt=p.magical && p.trajectory==Trajectory::Geodesic;
        if((!bolt && !p.ballistic()) || !(p.duration>0))return;
        const auto &s=w.terrain().space();
        const auto &atk=w.catalog().attacks.at(w.catalog().units.at(a.base).attack);
        const auto up=s.up(p.launch);
        const auto v=bolt?p.flight*(1./p.duration):
            s.transport(p.from_base,p.launch,p.flight)*(s.normal_scale(p.launch)/p.duration)
            + up*((p.to_height-p.from_height+4*p.arc)/p.duration);
        const auto carry=s.transport(a.position,p.launch,a.velocity_tangent);
        full=atk.flight_speed;
        speed=s.norm(v-carry);
        const double motion=s.norm(carry);
        if(motion>.35*speed && motion>1e-6) {
            // Carry is clamped at 35% of the release speed.
            const double proj=.35*s.dot(v,carry)/motion;
            speed=(std::sqrt(proj*proj+(1-.35*.35)*s.dot(v,v))-proj)/(1-.35*.35);
        }
        const auto frame=s.frame(a.position);
        const auto delta=s.log(a.position,b.position);
        const auto yaw=std::atan2(s.dot(delta,frame.east),s.dot(delta,frame.north));
        const auto axis=s.frame(a.position,yaw);
        const auto target=s.transport(b.position,a.position,b.velocity_tangent);
        const auto velocity=s.transport(p.launch,a.position,v);
        gravity=8*p.arc/(p.duration*p.duration);
        loft=std::atan2(s.dot(velocity,axis.up),s.dot(velocity,axis.north));
        pitch=a.facing_pitch;
        offset=std::atan2(s.dot(velocity,axis.east),s.dot(velocity,axis.north));
        charge=p.charge_fraction;
        // A bolt's power can be mana limited. Its elapsed charge cannot
        // generally be recovered from the fraction, so leave draw unset.
        if(!bolt)draw=charge*bow_draw_time;
        clock=a.weapon.elapsed;
        own_side=s.dot(a.velocity_tangent,axis.east);
        own_forward=s.dot(a.velocity_tangent,axis.north);
        own_up=s.dot(a.velocity_tangent,axis.up);
        side=s.dot(target,axis.east);
        radial=s.dot(target,axis.north);
        vertical=s.dot(target,axis.up);
        visible=w.sees_actor(a,b);
    }
    void sample(const World &w,const Projectile &p,const Actor &b) {
        if(!full)return;
        const auto &s=w.terrain().space();
        const auto center=s.offset(b.position,0.,1.,0.);
        const double distance=s.dist(center,p.position);
        ++samples;
        if(closest>=0 && closest<=distance)return;
        closest=distance;when=p.age;
        const auto ray=s.log(center,p.launch);
        const auto frame=s.frame(center);
        const auto transverse=s.frame(center,std::atan2(-s.dot(ray,frame.east),-s.dot(ray,frame.north)));
        const auto delta=s.log(center,p.position);
        miss_side=s.dot(delta,transverse.east);
        miss_up=s.dot(delta,transverse.up);
    }
    J row() const {
        return {{"speed",speed},{"full",full},{"gravity",gravity},{"draw",draw},{"visible",visible},
                {"release_fraction",charge},{"weapon_clock",clock},
                {"loft",loft},{"pitch",pitch},{"offset",offset},
                {"own_side",own_side},{"own_forward",own_forward},{"own_up",own_up},
                {"side",side},{"radial",radial},{"vertical",vertical},
                {"samples",samples},{"closest",closest},{"miss_side",miss_side},{"miss_up",miss_up},{"when",when}};
    }
};
} // namespace curved::field_lab
