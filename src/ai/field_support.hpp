#pragma once
#include "ai/field_facts.hpp"
#include "ai/field_policy.hpp"
#include <complex>
#include <stdexcept>

namespace curved::combat_ai::field::support {
// Compare the two wings in a local tangent plane. The enemy centroid gives
// the forward axis. Both sides use the same scorer. A moving contact outside
// the focus may lack a fresh sight ray until the next one-second refresh.
// Retain only its last measured point in that interval, never a live update.
using Axis=std::complex<float>;
struct Wing {
    float count=0,forward=0,lateral=0,distance=0,nearest=1000;
    float speed=0,drift=0,joining=0,leaving=0,known=0,toward=0;
    float projected=1000,second_moment=0,age=0;
    void add(Axis offset,Axis motion,Axis self,bool measured,float tracked,float range) {
        const auto destination=Axis{range,0}-offset;
        const float close=(motion*std::conj(destination)).real()/std::max(.1f,std::abs(destination));
        const float gap=std::abs(offset);
        ++count;forward+=offset.real();lateral+=offset.imag();
        distance+=gap;nearest=std::min(nearest,gap);
        speed+=motion.real();drift+=motion.imag();
        joining+=close>.85f;leaving+=close<-.85f;known+=measured;toward+=close;
        projected=std::min(projected,std::abs(offset+1.15f*(motion-self)));
        second_moment+=offset.imag()*offset.imag();
        age+=measured?std::clamp(tracked,0.f,1.f):0.f;
    }
};
inline void adjust(const Weights &net,const AutonomousObservation &o,Decision &d,Axis &move) {
    const float length=std::abs(move);
    if(length<=idle_radius)return;
    const auto visible=[&](unsigned i) {
        const auto &a=o.typed.objects[i];const auto &r=o.objects[i];
        return a.valid && a.actor && a.direction_known && r[AutoPresent]>0 && r[AutoVisible]>0;
    };
    const auto position=[&](unsigned i) {
        return Axis{o.objects[i][AutoForward],o.objects[i][AutoRight]};
    };
    const auto velocity=[&](unsigned i) {
        const auto &r=o.objects[i];
        return o.typed.objects[i].velocity_known?Axis{r[AutoObjectVelocityForward],r[AutoObjectVelocityRight]}:Axis{};
    };
    Axis heading{},pursuit{};
    float threats=0,range=1000,close=0;
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &r=o.objects[i];const auto &t=o.typed.objects[i];
        if(!t.valid || !t.actor || !t.direction_known || !t.state_known || !r[AutoPresent] ||
           r[AutoRelation]>=0 || (r[AutoVisible]<=0 && (r[AutoAge]<=0 || r[AutoAge]>=1.f)) ||
           attack_reach(r[AutoReach],t.capabilities)<=0)continue;
        const auto v=position(i);
        const float depth=std::abs(v);
        if(depth<.01f)continue;
        heading+=v/depth;
        if(visible(i))pursuit+=velocity(i);
        ++threats;
        range=std::min(range,depth);close+=depth<8;
    }
    const float norm=std::abs(heading);
    if(threats<2 || norm<.01f)return;
    const auto axis=heading/norm;
    const auto local=std::conj(axis);
    const auto &s=o.self;
    const auto self=Axis{s[AutoVelocityForward],s[AutoVelocityRight]}*local;
    const auto prior=move*local/length;
    std::array<Wing,2> sides{};
    float nearest=1000;
    for(unsigned i=0;i<autonomous_actor_rows;++i) {
        const auto &r=o.objects[i];const auto &t=o.typed.objects[i];
        if(!visible(i) || r[AutoRelation]<=0)continue;
        const auto v=position(i)*local,vel=velocity(i)*local;
        const bool left=v.imag()<0;
        sides[left].add(left?std::conj(v):v,left?std::conj(vel):vel,left?std::conj(self):self,
            t.velocity_known,r[Tracked],range);
        nearest=std::min(nearest,std::abs(v));
    }
    const auto &f=d.fighting;
    float confidence=0,weight=0;
    Axis change{};
    for(unsigned index=0;index<2;++index) {
        const auto &w=sides[index];
        if(!w.count)continue;
        const float sign=index?-1.f:1.f,inv=1.f/w.count;
        const float x=w.forward*inv,y=w.lateral*inv,span=std::max(.1f,std::hypot(x,y));
        const float spread=std::sqrt(std::max(0.f,w.second_moment*inv-y*y));
        Vec<40> context{threats/4,w.count/4,sides[1-index].count/4,range/30,x/15,y/15,
            w.distance*inv/15,nearest/15,w.speed*inv/8,w.drift*inv/8,w.joining*inv,w.leaving*inv,
            w.known*inv,w.toward*inv/8,(y+1.15f*w.drift*inv)/15,self.real()/8,sign*self.imag()/8,
            prior.real(),sign*prior.imag(),length/3,w.projected/15,spread/10,f[7],
            -(pursuit*local).real()/(8*threats),close/4,float(s[AutoAbilityBegin+27]>5),
            f[12],w.nearest/15,f[15],(range-x)/30,threats/(w.count+1),f[34],d.history[1],s[Exposed],
            w.age*inv,float(x>0),y/span,x/span,nearest/6,w.projected/6};
        for(float &v:context)v=std::clamp(v,-2.f,2.f);
        const auto bid=net.support(context);
        for(float v:bid)if(!std::isfinite(v))throw std::runtime_error("Invalid Field approach");
        if(index==0 || sides[0].count==0 || bid[0]>d.support_bids[0]) {
            d.support_input=context;d.support_bids=bid;
        }
        if(bid[0]<=0)continue;
        const float strength=std::min(1.f,bid[0]/.75f);
        weight+=strength;confidence=std::max(confidence,strength);
        change+=Axis{std::clamp(bid[2],-.4f,.15f),sign*std::clamp(bid[1],-1.2f,1.2f)}*strength;
    }
    if(weight==0)return;
    // Keep the original stride's maximum speed. Steering and pacing are
    // independent, and equally valuable opposite wings cancel laterally.
    change*=confidence/weight;
    const Axis direction=prior+Axis{0,change.imag()};
    const float rate=length*(1.f+change.real());
    const Axis adjusted=axis*direction*(rate/std::max(.01f,std::abs(direction)));
    const Axis delta=adjusted-move;
    d.support_delta={delta.real(),delta.imag()};
    move=adjusted;
}
} // namespace curved::combat_ai::field::support
