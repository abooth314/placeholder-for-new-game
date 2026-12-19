#pragma once
#include "ai/field_query.hpp"
#include "sim/autonomous_objectives.hpp"
#include <algorithm>
#include <cstdint>

namespace curved::field_team {
constexpr std::uint64_t reply_lifetime=90, intention_lifetime=105, membership_lifetime=150;
inline bool public_post(const AutonomousSighting &s) {
    return s.state_known && (s.object.kind==AutonomousKind::Site || s.object.kind==AutonomousKind::Stand) &&
           s.object.knowledge==AutonomousKnowledge::Public;
}
inline bool ready(const TeamReport &r,std::uint64_t now) {
    // Stagger updates independently of iteration order. One outstanding
    // question at a time, and a bounded wait for a dropped reply.
    const unsigned period=36+unsigned(12*std::clamp(1+r.preference,0.f,2.f));
    return !r.request || (now-r.request>=period &&
           (r.delivered>=r.request || now-r.request>reply_lifetime));
}
inline void announce(AutonomousScene &scene,std::uint64_t now,bool asked,int faction,
                     const auto &space,const auto &position,AutonomousObjectiveStats &stats) {
    auto &r=scene.team;
    if(r.faction!=faction)return;
    if(asked && ready(r,now)) {
        r.request=now;
        ++stats.team_requests;
    }
    if(!r.request || now-r.request>membership_lifetime)return;
    for(const auto &s:scene.objects)if(s.object.id==scene.goal && public_post(s)) {
        r.post=s.object.id;
        r.announce=now;
        r.arrived=space.dist(position,s.object.point)<24;
        return;
    }
    // A pilot may break off briefly to fight while still covering a post.
    // A new explicit destination withdraws the old announcement at once.
    if(scene.goal)r.post=0;
}
inline void receive(AutonomousScene &scene,std::uint64_t now,int faction,float preference,
                    const auto &directory,const auto &same_team,AutonomousObjectiveStats &stats) {
    auto &r=scene.team;
    if(r.faction!=faction)r={};
    r.faction=faction;
    r.preference=preference;
    if(!r.request || r.delivered>=r.request || now<=r.request || now-r.request>reply_lifetime)return;
    r.sites.clear();
    r.delivered=now;
    r.peers=r.earlier=0;
    ++stats.team_replies;
    for(const auto &s:scene.objects)if(public_post(s))r.sites.push_back({s.object.id});
    // All observations precede action application. Restrict this census
    // to previously committed, short-lived announcements and sum integers.
    for(const auto &[ref,other]:directory) {
        const auto &p=other.team;
        if(&other==&scene || p.faction!=faction || !p.request || p.request>=now ||
           now-p.request>membership_lifetime)continue;
        const auto relation=same_team(ref,other.body);
        if(!relation)continue;
        ++r.peers;
        r.earlier+=p.preference<preference;
        if(!p.post || p.announce>=now || now-p.announce>intention_lifetime)continue;
        for(auto &s:r.sites)if(s.post==p.post) {
            ++stats.team_reports;
            ++s.claimed;
            s.ahead+=p.preference<preference;
            s.same_role+=relation==2;
            s.arrived+=p.arrived;
            break;
        }
    }
}
inline void inform(const TeamReport &r,std::uint64_t now,std::uint64_t post,auto &row) {
    namespace fq=combat_ai::field;
    if(!r.delivered || now-r.delivered>reply_lifetime)return;
    for(const auto &s:r.sites)if(s.post==post) {
        row[fq::TeamReply]=1;
        row[fq::ReplyAge]=float(now-r.delivered)/reply_lifetime;
        row[fq::Claimed]=float(s.claimed);
        row[fq::Ahead]=float(s.ahead);
        row[fq::SameRole]=float(s.same_role);
        row[fq::Arrived]=float(s.arrived);
        row[fq::Peers]=float(r.peers);
        row[fq::Earlier]=float(r.earlier);
        break;
    }
}
} // namespace curved::field_team
