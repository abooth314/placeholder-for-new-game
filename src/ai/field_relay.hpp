#pragma once
#include "ai/field_policy.hpp"
#include "ai/typed_io.hpp"
#include "sim/autonomous_objectives.hpp"

namespace curved::combat_ai::field {
// The mode owns the rules for pickup, mounting and delivery. These features
// have no team index, absolute direction, object ID, task key or private state.
// A public stand and its flag are distinct objects, even at the same point.
inline Vec<32> relay_features(const AutonomousObservation &o,unsigned slot,float hp,float foes,float allies) {
    if(slot<autonomous_actor_rows || slot>=autonomous_objects)return {};
    const auto &r=o.objects[slot];
    const auto &row=o.typed.objects[slot];
    if(!r[AutoPresent] || !row.direction_known)return {};
    const auto kind=[&](AutonomousKind k){return float(r[AutoStateBegin+unsigned(k)]>0);};
    const float flag=kind(AutonomousKind::Flag),stand=kind(AutonomousKind::Stand);
    const float carrier=kind(AutonomousKind::Carrier),site=kind(AutonomousKind::Site);
    const float cargo=float(o.self[AutoContextBegin+5]>0);
    if(!flag && !stand && !carrier && !(site && cargo))return {};
    const float friendly=float(r[AutoRelation]>0),hostile=float(r[AutoRelation]<0);
    const float known=float(row.state_known);
    const float available=float(known && r[typed_scene_state+1]>0);
    const float carried=float(known && r[typed_scene_state+3]>0);
    const float dropped=float(known && r[typed_scene_state+4]>0);
    const float free=flag*available*(1-carried);
    const float use=float(known && r[AutoUseEligible]>0);
    const float home=stand*friendly;
    const float distance=std::min(2.f,r[AutoDistance]/64.f);
    return {flag,stand,carrier,site, friendly,hostile,known,available,
            dropped,carried,cargo,distance, float(row.current_goal),use,hp,foes,
            allies,free*friendly*(1-dropped),free*hostile,flag*friendly*dropped,
            flag*hostile*dropped,home,stand*hostile,home*cargo,
            free*friendly*(1-dropped)*cargo,flag*carried,free*hostile*cargo,site*friendly*cargo,
            carrier*friendly,carrier*hostile,use*free,use*carried};
}

inline Vec<4> relay_scores(const Weights &net,const Vec<32> &x) {
    if(!x[0] && !x[1] && !x[2] && !x[3])return {};
    auto y=net.relay(x);
    // The four normalized bids enter the units of their respective logits.
    constexpr float gain[]={12,12,30,24};
    for(unsigned i=0;i<y.size();++i)y[i]*=gain[i];
    return y;
}
} // namespace curved::combat_ai::field
