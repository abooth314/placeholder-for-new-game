#pragma once
#include "ai/field_policy.hpp"
#include "ai/typed_io.hpp"
#include "sim/autonomous_objectives.hpp"
#include <algorithm>
#include <cmath>

namespace curved::combat_ai::field {
// A public deployment axis and public posts form a local chart. This does
// not need an enemy spawn point, an absolute map orientation or a roster
// index. Two pilots can prefer different jobs using their ordinary life seed.
struct PublicPosts {
    unsigned count=0;
    float low=1.e10f,high=0,axis_f=0,axis_r=0;
    static bool mapped(const AutonomousObservation &o,unsigned i) {
        if(i<autonomous_actor_rows || i>=autonomous_objects)return false;
        const auto &row=o.objects[i];
        const auto &m=o.typed.objects[i];
        return row[MappedPost]>0 && row[AutoPresent]>0 && m.valid && !m.actor && m.state_known &&
               m.knowledge==unsigned(AutonomousKnowledge::Public) && m.fine_kind==unsigned(AutonomousKind::Site);
    }
    explicit PublicPosts(const AutonomousObservation &o) {
        if(!o.self[GateSlot])return;
        for(unsigned i=autonomous_actor_rows;i<autonomous_objects;++i)if(mapped(o,i)) {
            const auto &r=o.objects[i];
            const float f=r[PostForward],s=r[PostRight],length=std::hypot(f,s);
            low=std::min(low,length);
            // Geometric tie break so reordering the scene cannot rotate the frame.
            if(length>high || (length==high && (f>axis_f || (f==axis_f && s>axis_r)))) {
                high=length;axis_f=f;axis_r=s;
            }
            ++count;
        }
    }
    bool active() const {return count>=3 && high-low>48.f;}
    Vec<64> features(const AutonomousObservation &o,unsigned i,float baseline,float nearest,float hp,
                     float allies,float foes) const {
        const auto &s=o.self;
        const auto &r=o.objects[i];
        const auto &m=o.typed.objects[i];
        const float f=r[PostForward],b=r[PostRight],length=std::hypot(f,b);
        const float depth=std::clamp((length-low)/std::max(1.f,high-low),0.f,1.f);
        const float side=std::clamp(2.3f*(axis_f*b-axis_r*f)/std::max(1.f,high*length),-1.f,1.f);
        const float first=float(length<=low+4),last=float(length>=high-4);
        const float x=s[AutoLifeSeedReal],y=s[AutoLifeSeedImag];
        const float d=r[AutoDistance],distance=std::min(1.6f,d/500),near=80/(80+d),close=float(d<18);
        const float own=float(r[AutoRelation]>0),enemy=float(r[AutoRelation]<0);
        const float open=r[CanChannel],occupied=r[AutoOccupied],contested=r[typed_scene_state+2];
        const float alarm=float(m.scene_seconds>0),current=float(m.current_goal);
        const float threat=std::clamp(1-nearest/30,0.f,1.f);
        const float mounted=s[AutoMounted],wait=s[AutoAbilityBegin+38],failed=s[AutoAbilityBegin+37];
        const float use=r[AutoUseEligible],hard=float(nearest<10),far=float(d>32);
        return {baseline/12,depth,first,last,side,side*side,x,y,
                x*x,y*y,first*x,side*y,last*x,depth*depth,distance,near,
                close,use,own,enemy,contested,open,occupied,alarm,
                current,threat,allies,foes,hp,mounted,wait,failed,
                first*side,first*side*side,first*side*y,open*current,alarm*near,alarm*close,own*contested,open*contested,
                own*current,current*close,own*near,near*open,near*contested,occupied*current,enemy*current,first*own,
                first*open,failed*current,wait*current,threat*close,threat*use,hard,hard*use,hard*close,
                far,far*threat,far*current,far*wait,far*open,near*current,current*contested,1};
    }
};
} // namespace curved::combat_ai::field
