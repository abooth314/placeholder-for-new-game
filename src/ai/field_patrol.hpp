#pragma once
#include "ai/field_recovery.hpp"
#include <algorithm>

namespace curved::combat_ai::field {
// Two publicly marked stands provide a reference for the whole trip. A
// teammate can advertise a guard assignment, never an enemy position.
// The two life samples have no relation to a bank, class or map direction.
struct Patrol {
    unsigned base=autonomous_none,opposite=autonomous_none;
    bool lost=false,held=false,seen=false;
    explicit Patrol(const AutonomousObservation &o,const Recovery &recovery) {
        if(o.self[AutoContextBegin+5]>0)return; // delivery has a separate head
        lost=recovery.active;
        held=recovery.both;
        seen=recovery.seen;
        for(unsigned i=autonomous_actor_rows;i<autonomous_objects;++i) {
            const auto &r=o.objects[i];
            const auto &m=o.typed.objects[i];
            if(!r[AutoPresent] || !current_scene_sample(r[AutoAge]) || !m.valid || m.actor ||
               !m.state_known || !m.direction_known || m.knowledge!=unsigned(AutonomousKnowledge::Public) ||
               m.fine_kind!=unsigned(AutonomousKind::Stand))continue;
            if(r[AutoRelation]>0)base=i;
            if(r[AutoRelation]<0)opposite=i;
        }
    }
    bool active() const {return base<autonomous_objects && opposite<autonomous_objects;}
    Vec<3> bid(const Weights &net,const AutonomousObservation &o,unsigned i,
               float hp,float friends,float foes,float nearest) const {
        if(!active() || i<autonomous_actor_rows || i>=autonomous_objects)return {};
        const auto &m=o.typed.objects[i];
        const auto &r=o.objects[i];
        if(!r[AutoPresent] || !r[AutoRelation] || !m.valid || m.actor || !m.direction_known ||
           !m.state_known || !current_scene_sample(r[AutoAge]))return {};
        const bool marked=m.knowledge==unsigned(AutonomousKnowledge::Public);
        const bool moving=m.fine_kind==unsigned(AutonomousKind::Carrier) && r[typed_scene_state+3]>0;
        const float home=i==base,away=i==opposite;
        const float take=marked && m.fine_kind==unsigned(AutonomousKind::Flag) && r[AutoRelation]<0 &&
                         r[typed_scene_state+1] && !r[typed_scene_state+3] && !r[typed_scene_state+4];
        const float escort=moving && r[AutoRelation]>0 && marked;
        const float thief=moving && r[AutoRelation]<0 && r[AutoVisible];
        if(!home && !away && !take && !escort && !thief)return {};
        const auto &b=o.objects[base];
        const float x=o.self[AutoLifeSeedReal],y=o.self[AutoLifeSeedImag];
        const float danger=nearest<10,busy=foes>friends,current=m.current_goal;
        const float d=r[AutoDistance],distance=std::min(1.6f,d/500),near=d<10,far=d>36;
        const float reply=b[TeamReply]>0 && b[Peers]>0 && b[ReplyAge]>=0 && b[ReplyAge]<=1;
        const float peers=reply?b[Peers]:0,stale=reply?b[ReplyAge]:0;
        const float rank=reply?(b[Earlier]+.5f)/(peers+1):(x+1)/2;
        const float load=reply?b[Claimed]/10:0,onpost=reply?b[Arrived]/10:0;
        const float ahead=reply?b[Ahead]/10:0;
        const auto logits=net.patrol({
            home,away,take,escort,thief,float(lost),float(held),float(seen),
            x,y,hp,friends,foes,danger,busy,current,
            distance,near,far,80/(80+d),rank,reply,peers/10,stale,
            load,ahead,onpost,home*rank,away*rank,take*rank,escort*rank,
            home*lost,away*lost,take*lost,escort*lost,home*held,away*held,
            home*seen,away*seen,take*seen,escort*seen,home*distance,
            escort*distance,take*distance,home*load,home*onpost,home*current,
            escort*current,home*near,escort*near,take*near,thief*near,
            take*far,escort*far,thief*far,home*danger});
        // A question is always an individual decision. Team assignments
        // require a live participant. In a solo drill the only runner must
        // not assume a teammate is available based on a life preference.
        // Keep the independent relay, escort and recovery heads available.
        if (!reply) return {0,0,logits[2]};
        return {32*logits[0],12*logits[1],logits[2]};
    }
};
} // namespace curved::combat_ai::field
