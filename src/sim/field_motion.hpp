#pragma once
#include "ai/combat_learner.hpp"
#include "ai/field_query.hpp"
#include "sim/combat_context.hpp"
#include "sim/limits.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
// Input consists entirely of already visible samples. Smooth at the contact,
// then transport the result into the pilot's frame just like raw velocity.
// A camera turn does not count as movement by the other actor.
inline void observe_field_motion(ObservedMotion &m,const CombatContactMemory &r,
        std::array<float,combat_ai::autonomous_object_values> &row,
        const h3::Space &space,h3::Vec origin,const h3::Frame &frame) {
    namespace f=combat_ai::field;
    if(!r.ref || !r.last_seen || r.confirmed_dead)return;
    const double speed=space.norm(r.velocity);
    if(!m.samples || m.ref!=r.ref || r.last_seen<m.tick ||
       (m.tick!=r.last_seen && (m.tick!=r.previous_seen || r.last_seen-m.tick>combat_ai::decision_ticks))) {
        m={r.ref,r.last_seen,r.velocity,r.velocity,speed,0.,2.,0.,1};
    } else if(m.tick!=r.last_seen) {
        const double seconds=(r.last_seen-m.tick)*limits::step;
        const auto prior=space.transport(r.previous_point,r.point,m.last);
        const auto mean=space.transport(r.previous_point,r.point,m.mean);
        const double mix=1.-std::exp(-seconds/.72);
        const double scale=speed*space.norm(prior);
        // Treat near-stationary jitter as uninformative. A substantial
        // reversal and a gentle bend in the same direction differ markedly.
        const double turn=scale>1.?std::clamp(.5-.5*space.dot(prior,r.velocity)/scale,0.,1.):0.;
        m.mean=mean*(1.-mix)+r.velocity*mix;
        m.speed+=(speed-m.speed)*mix;
        m.variability=std::min(1.,m.variability*std::exp(-seconds/1.45)+turn*.62);
        m.since_turn=turn>.65?0.:std::min(2.,m.since_turn+seconds);
        m.duration=std::min(10.,m.duration+seconds);
        m.last=r.velocity;m.tick=r.last_seen;
        m.samples=std::min(100u,m.samples+1);
    }
    const auto mean=space.transport(r.point,origin,m.mean);
    row[f::MeanForward]=static_cast<float>(space.dot(mean,frame.north));
    row[f::MeanRight]=static_cast<float>(space.dot(mean,frame.east));
    row[f::MeanUp]=static_cast<float>(space.dot(mean,frame.up));
    row[f::MeanSpeed]=static_cast<float>(m.speed);
    row[f::Variability]=static_cast<float>(m.variability);
    row[f::SinceTurn]=static_cast<float>(m.since_turn);
    row[f::Tracked]=static_cast<float>(m.duration);
}
} // namespace curved
