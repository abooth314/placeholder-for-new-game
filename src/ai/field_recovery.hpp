#pragma once
#include "ai/field_relay.hpp"
#include "sim/objective_clock.hpp"

namespace curved::combat_ai::field {
// The public stand is an interception opportunity when the thief goes
// out of sight. Neither identity nor a guessed carrier position enters a bid.
struct Recovery {
    bool active=false, both=false, seen=false;
    explicit Recovery(const AutonomousObservation &o) {
        bool own=false,other=false,theft=false;
        for(unsigned i=autonomous_actor_rows;i<autonomous_objects;++i) {
            const auto &r=o.objects[i];
            const auto &m=o.typed.objects[i];
            if(!r[AutoPresent] || !current_scene_sample(r[AutoAge]) || !m.valid || m.actor || !m.state_known)continue;
            const auto kind=AutonomousKind(m.fine_kind);
            if(kind==AutonomousKind::Carrier && r[AutoRelation]<0 && r[AutoVisible] &&
               r[typed_scene_state+3] && m.direction_known)seen=true;
            if(m.knowledge!=unsigned(AutonomousKnowledge::Public))continue;
            if(kind==AutonomousKind::Stand) {
                own|=r[AutoRelation]>0;
                other|=r[AutoRelation]<0;
            }
            if(kind==AutonomousKind::Flag && r[typed_scene_state+3]) {
                theft|=r[AutoRelation]>0;
                both|=r[AutoRelation]<0;
            }
        }
        active=own && other && theft;
    }
    Vec<2> bid(const Weights &net,const AutonomousObservation &o,unsigned i,
               float hp,float allies,float foes,float nearest) const {
        if(!active || i<autonomous_actor_rows || i>=autonomous_objects)return {};
        const auto &r=o.objects[i];
        const auto &m=o.typed.objects[i];
        if(!r[AutoPresent] || !r[AutoRelation] || !m.valid || m.actor || !m.state_known ||
           !m.direction_known || !current_scene_sample(r[AutoAge]))return {};
        const bool enemy=r[AutoRelation]<0;
        const bool stand=m.fine_kind==unsigned(AutonomousKind::Stand) &&
                         m.knowledge==unsigned(AutonomousKnowledge::Public);
        const bool carrier=m.fine_kind==unsigned(AutonomousKind::Carrier) && r[typed_scene_state+3] &&
                           (r[AutoVisible] || (!enemy && m.knowledge==unsigned(AutonomousKnowledge::Public)));
        if(!stand && !carrier)return {};
        const float attack=stand && enemy,guard=stand && !enemy,thief=carrier && enemy,escort=carrier && !enemy;
        const float cargo=o.self[AutoContextBegin+5]>0;
        const float x=o.self[AutoLifeSeedReal],y=o.self[AutoLifeSeedImag],d=r[AutoDistance];
        const float distance=std::min(1.6f,d/500),close=d<12,danger=nearest<10;
        const auto logits=net.recovery({
            attack,guard,thief,escort, float(both),float(seen),cargo,x,
            y,hp,allies,foes, distance,80/(80+d),close,float(m.current_goal),
            float(foes>allies),float(d>36),danger,float(hp<.35f),attack*both,guard*both,attack*x,guard*x,
            attack*y,guard*y,attack*cargo,guard*cargo,thief*cargo,escort*x,escort*y,
            attack*seen,guard*seen,escort*seen,attack*distance,guard*distance,
            escort*distance,escort*both,thief*danger,thief*close});
        return {20*logits[0],8*logits[1]};
    }
};
} // namespace curved::combat_ai::field
