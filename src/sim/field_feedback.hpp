#pragma once
#include "ai/combat_learner.hpp"
#include "sim/entities.hpp"
#include "sim/rune.hpp"
#include <algorithm>

namespace curved {
inline void apply_contact_releases(Actor &actor,const combat_ai::PerceptionDecision &decision) {
    auto &search=actor.combat_search;
    search.released.fill(0);
    // A pending decision may outlive a contact. A replacement must never
    // inherit its predecessor's release or one-sweep exclusion.
    for(unsigned slot=0;slot<std::min(actor.combat_contacts.size(),decision.contacts.size());++slot)
        if((decision.release_mask & (1U<<slot)) && decision.contacts[slot] &&
           actor.combat_contacts[slot].ref==decision.contacts[slot]) {
            search.released[slot]=decision.contacts[slot];
            actor.combat_contacts[slot]={};
            if(search.field_enabled)++search.field_released;
        }
}

// Answer freshness is part of the pilot's own history. Asking about one
// subject never marks another one as inspected when rows are rearranged.
inline void field_inspections(CombatSearchState &search,combat_ai::Sample &sample,
        combat_ai::SenseRequest request,std::uint64_t tick) {
    namespace ai=combat_ai;
    namespace fq=ai::field;
    auto &o=sample.autonomous_observation;
    constexpr unsigned horizon=72; // Six full probe cooldowns at most.
    const bool measured=o.self[fq::ReplyStatus]>0 && o.self[fq::ReplySlot]>0;
    std::erase_if(search.inspections,[&](const auto &entry) {
        return tick<entry.tick || tick-entry.tick>=horizon ||
            (measured && entry.subject==request.target && entry.kind==request.kind);
    });
    if(measured)search.inspections.push_back({request.target,tick,request.kind});
    for(unsigned i=0;i<ai::autonomous_actor_rows;++i) {
        auto &r=o.objects[i];
        r[fq::InspectedEffects]=r[fq::InspectedCover]=0;
        const auto &facts=o.typed.objects[i];
        if(!facts.valid || !facts.actor || !facts.identity || facts.identity!=sample.autonomous_ids[i] ||
           r[ai::AutoPresent]<=0 || r[ai::AutoVisible]<=0)continue;
        for(const auto &entry:search.inspections)if(entry.subject==facts.identity) {
            const auto channel=entry.kind==ai::SenseKind::Effects?fq::InspectedEffects:fq::InspectedCover;
            r[channel]=1.f-float(tick-entry.tick)/horizon;
        }
    }
}
// Preserve parity with the last-known locations in the public bot packet.
// Do not resolve an awareness record to a live actor or use its present pose.
inline void field_evidence(const Actor &actor,combat_ai::AutonomousObservation &o,
                           const h3::Space &space,double now,std::span<const GroundRune> runes) {
    namespace fq=combat_ai::field;
    auto &s=o.self;
    std::fill(s.begin()+fq::HasEvidence,s.begin()+fq::InformationEnd,0.f);
    s[fq::CamouflageRemaining]=float(std::max(0.,actor.camouflage_until-now));
    const auto frame=space.frame(actor.position,actor.yaw);
    double best=-1;
    for(const auto &entry:actor.awareness) {
        const auto at=std::max(entry.stimulated_at,entry.seen_at);
        if(entry.state==Awareness::Unaware || entry.expires_at<=now || at<0 || at>now ||
           at<=best || !space.valid(entry.last_known))continue;
        if(std::ranges::any_of(actor.combat_contacts,[&](const auto &c) {
            return c.ref==entry.target.ref && c.confirmed_dead;
        }))continue;
        best=at;
        const auto p=space.log(actor.position,entry.last_known);
        s[fq::HasEvidence]=1;
        s[fq::EvidenceForward]=static_cast<float>(space.dot(p,frame.north));
        s[fq::EvidenceRight]=static_cast<float>(space.dot(p,frame.east));
        s[fq::EvidenceHeight]=float(space.height(entry.last_known)-space.height(actor.position));
        s[fq::EvidenceAge]=static_cast<float>(now-at);
        s[fq::Suspicion]=static_cast<float>(std::clamp(entry.suspicion,0.,1.));
    }
    // Only the owner's placement, independent of anything in its blast radius.
    for(const auto &r:runes)if(r.caster==actor.handle.ref && r.expires_at>now) {
        const auto p=space.log(actor.position,r.site.position);
        s[fq::HasRune]=1;
        s[fq::RuneForward]=static_cast<float>(space.dot(p,frame.north));
        s[fq::RuneRight]=static_cast<float>(space.dot(p,frame.east));
        s[fq::RuneUp]=static_cast<float>(space.dot(p,frame.up));
        s[fq::RuneArmed]=now>=r.arms_at;
        break;
    }
}
// Called after the ordinary visibility, cover/effects and terrain operators.
// Only return measurements. Subject identity is rebound to THIS observation.
inline void field_feedback(Actor &actor,combat_ai::Sample &sample,combat_ai::SenseRequest request,
                           const h3::Space &space,std::uint64_t tick,double now) {
    namespace ai=combat_ai;
    namespace fq=ai::field;
    using ai::SenseKind;
    auto &search=actor.combat_search;
    auto &s=sample.autonomous_observation.self;
    const auto &x=sample.input.observation;
    // Gate data is populated by autonomous_objectives before the probe replies.
    std::fill(s.begin()+fq::SearchReady,s.begin()+fq::GateSlot,0.f);
    std::fill(s.begin()+fq::ProbeReady,s.begin()+fq::HasEvidence,0.f);
    const auto &goal=sample.terrain_points[static_cast<unsigned>(ai::TerrainTarget::Objective)];
    s[fq::SearchReady]=!search.pending && (!search.decision_tick || tick-search.decision_tick>=ai::search_interval_ticks);
    s[fq::Radius]=search.geometry?static_cast<float>(search.geometry->volume.max_radius):0;
    std::fill(s.begin()+fq::LastInner,s.begin()+fq::AttentionEnd,0.f);
    if(search.geometry) {
        const auto &g=*search.geometry;
        s[fq::LastInner]=float(g.volume.min_radius);
        s[fq::LastArc]=float(g.volume.far_half_width);
        const double yaw=space.transport_yaw(g.ground,actor.position,g.yaw)-actor.yaw;
        s[fq::LastForward]=float(std::cos(yaw));
        s[fq::LastRight]=float(std::sin(yaw));
    }
    // A four-request local clock gives the policy a way to revisit blind
    // sectors, including while its current target remains in view.
    constexpr std::array<float,4> quarter{0,1,0,-1};
    s[fq::ScanSin]=quarter[search.field_requests%4];
    s[fq::ScanCos]=quarter[(search.field_requests+1)%4];
    for(unsigned group=0;group<3;++group) {
        s[fq::Admitted]+=search.admitted[group];
        s[fq::Confirmed]+=search.area_count[group];
        s[fq::FriendsInView+group]=float(search.area_count[group]);
    }
    // Only the normalized radius cost is visible. Never give away candidate
    // counts from the broad phase or anything hidden by occlusion.
    s[fq::SweepCost]=s[fq::Radius]*s[fq::Radius]/(160.f*160.f);
    s[fq::SearchAgeSeconds]=static_cast<float>((tick-search.sweep_tick)*limits::step);
    s[fq::Sneaking]=actor.sneaking;
    s[fq::WardActive]=actor.ward_active(now);
    s[fq::ChargeReady]=actor.sneak_vanish_ready;
    if(request.kind!=SenseKind::None) {
        search.last_probe_tick=tick;
        search.last_probe=request.kind;
    }
    s[fq::ProbeReady]=!search.last_probe_tick || tick-search.last_probe_tick>=12;
    s[fq::PreviousProbe]=static_cast<float>(search.last_probe);
    const bool ahead=sample.terrain_points[static_cast<unsigned>(ai::TerrainTarget::Ahead)].has_value();
    s[fq::CanFloor]=x[ai::CanProbeTerrain] && ahead;
    s[fq::CanRoute]=s[fq::CanFloor] && x[ai::CanProbeRoute] && goal &&
                    probe_in_range(space,actor.position,*goal,true);
    s[fq::CanView]=s[fq::CanFloor] && x[ai::CanProbeView] && sample.terrain_view.has_value();
    if(request.kind==SenseKind::Effects || request.kind==SenseKind::Cover) {
        // Combat contacts and the typed actor packet have different slot
        // ranges. A successful legacy lookup alone cannot qualify a reply.
        s[fq::ReplyStatus]=-1;
        const auto begin=sample.autonomous_ids.begin(),end=begin+ai::autonomous_actor_rows;
        const auto it=std::find(begin,end,request.target);
        if(it!=end && request.target && x[ai::SenseStatus]>0 && std::find(it+1,end,request.target)==end) {
            const auto slot=static_cast<unsigned>(it-begin);
            const auto &facts=sample.autonomous_observation.typed.objects[slot];
            const auto &row=sample.autonomous_observation.objects[slot];
            if(facts.valid && facts.actor && facts.identity==request.target && row[ai::AutoPresent]>0 &&
               (row[ai::AutoVisible]>0 || (request.kind==SenseKind::Cover && x[ai::SenseStatus]==.5f))) {
                s[fq::ReplyStatus]=x[ai::SenseStatus];
                s[fq::ReplySlot]=static_cast<float>(1+slot);
            }
        }
        if(s[fq::ReplySlot]) {
            if(request.kind==SenseKind::Cover) {
                s[fq::CoverHere]=x[ai::SenseHere];s[fq::CoverLeft]=x[ai::SenseHere+1];s[fq::CoverRight]=x[ai::SenseHere+2];
            } else {
                for(unsigned i=0;i<ai::observed_effects_per_side;++i) {
                    const auto offset=i*ai::EffectFeatures;
                    const auto effect=[&](unsigned base) {return x[base+offset+ai::EffectIdLow] || x[base+offset+ai::EffectIdHigh];};
                    if(effect(ai::SensePositiveEffects))s[fq::Positive]=1;
                    if(effect(ai::SenseNegativeEffects))s[fq::Negative]=1;
                }
            }
        }
    }
    field_inspections(search,sample,request,tick);
    const auto &reply=actor.combat_terrain;
    if(!reply || !x[ai::TerrainResultKind] || tick<reply->tick ||
       (tick-reply->tick>15 && reply->status!=ai::TerrainReply::Pending))return;
    const auto kind=reply->request.kind;
    const bool ready=reply->status==ai::TerrainReply::Ready;
    s[fq::TerrainKind]=static_cast<float>(kind);
    s[fq::TerrainStatus]=static_cast<float>(reply->status);
    // A route to an abandoned post cannot describe a replacement objective.
    // Floor and exposure tests sample the point four metres ahead. Once
    // that point or the last observed viewer moves substantially, discard
    // the old boolean instead of treating it as a fresh fact about this view.
    const auto &front=sample.terrain_points[static_cast<unsigned>(ai::TerrainTarget::Ahead)];
    const bool applicable=kind==SenseKind::Route ?
        goal && space.dist(*goal,reply->request.point)<.2 :
        front && space.dist(*front,reply->request.point)<2. &&
        (kind!=SenseKind::View || (sample.terrain_view && space.dist(*sample.terrain_view,reply->request.view_from)<2.));
    if(!applicable || reply->request.geometry_revision!=sample.terrain_revision) {
        s[fq::TerrainStatus]=static_cast<float>(ai::TerrainReply::Stale);
        return;
    }
    if(kind==SenseKind::Route) {
        if(ready) {
            s[fq::RouteLength]=static_cast<float>(std::min(reply->length,120.));
            // The direct sweep is deliberately omitted past the native
            // budget's distance limit. A returned corner still describes
            // a turn, even when no straight-line verdict was computed.
            s[fq::Detour]=reply->direct==false || reply->path[ai::path_samples].has_value();
        }
        s[fq::NoRoute]=reply->status==ai::TerrainReply::Unreachable;
    } else if(kind==SenseKind::Floor) {
        s[fq::NoFloor]=reply->status==ai::TerrainReply::NoSupport;
    } else if(kind==SenseKind::View && ready) {
        s[fq::Exposed]=reply->visible.value_or(false);
    }
}
} // namespace curved
