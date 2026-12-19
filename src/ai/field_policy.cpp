#include "ai/field_policy.hpp"
#include "ai/field_attention.hpp"
#include "ai/field_facts.hpp"
#include "ai/field_exchange.hpp"
#include "ai/field_formation.hpp"
#include "ai/field_support.hpp"
#include "ai/field_movement.hpp"
#include "ai/field_release.hpp"
#include "ai/field_relay.hpp"
#include "ai/field_escort.hpp"
#include "ai/field_recovery.hpp"
#include "ai/field_patrol.hpp"
#include "ai/field_departure.hpp"
#include "ai/field_dispatch.hpp"
#include "ai/field_balance.hpp"
#include "ai/field_detour.hpp"
#include "ai/field_footing.hpp"
#include "ai/typed_io.hpp"
#include "sim/autonomous_objectives.hpp"
#include "sim/weapon.hpp"
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace curved::combat_ai::field {
namespace {
using Row=Vec<autonomous_object_values>;
constexpr auto site=static_cast<unsigned>(AutonomousKind::Site);
constexpr auto exit_kind=static_cast<unsigned>(AutonomousKind::Exit);
constexpr auto state=typed_scene_state;
static_assert(AutoStateBegin + exit_kind + 1 == state);
constexpr float pi=std::numbers::pi_v<float>;
float flag(bool value) { return value?1.f:0.f; }
float fraction(float v,float capacity) { return capacity>0?std::clamp(v/capacity,0.f,1.f):0.f; }
float angle(const Row &r) { return std::atan2(r[AutoRight],r[AutoForward]); }
bool kind(const Row &r,unsigned id) { return r[AutoStateBegin+id]>0; }
template<std::size_t N> unsigned best(const Vec<N> &scores) {
    if (!std::ranges::all_of(scores,[](float v){return std::isfinite(v);}))
        throw std::runtime_error("Invalid Field scores");
    return static_cast<unsigned>(std::max_element(scores.begin(),scores.end())-scores.begin());
}
struct Summary {
    float hostiles=0,allies=0,left=0,right=0,seen_bearing=0,old_bearing=0,nearest=1.e10f;
    float old_distance=0,age=3.f,near_friends=0,near_foes=0;
    bool remembered=false;
};
Summary summarize(const AutonomousObservation &o) {
    Summary s;
    for(unsigned i=0;i<autonomous_objects;++i) {
        const auto &r=o.objects[i];const auto &f=o.typed.objects[i];
        if(r[AutoPresent]<=0) continue;
        if(i<autonomous_actor_rows) {
            if(r[AutoVisible]>0 && r[AutoRelation]>0) {
                ++s.allies;
                s.near_friends+=flag(r[AutoDistance]<8);
            }
            if(r[AutoRelation]>=0 || !f.direction_known) continue;
            if(r[AutoVisible]>0) {
                ++s.hostiles;
                s.near_foes+=flag(r[AutoDistance]<8);
                if(r[AutoDistance]<s.nearest) {s.nearest=r[AutoDistance];s.seen_bearing=angle(r)/pi;}
            } else if(r[AutoAge]>=0 && r[AutoAge]<s.age) {
                s.age=r[AutoAge];s.remembered=true;s.old_bearing=angle(r);s.old_distance=r[AutoDistance];
            }
        } else if(kind(r,static_cast<unsigned>(AutonomousKind::Stand)) && f.state_known && r[AutoVisible]>0) {
            s.left=std::max(s.left,flag(f.variant==1));
            s.right=std::max(s.right,flag(f.variant==2));
        }
    }
    return s;
}
Vec<32> candidate(const AutonomousObservation &o,unsigned i,float cue,float hp,float reach,float group_allies) {
    const auto &r=o.objects[i];
    const bool actor=i<autonomous_actor_rows;
    const float d=r[AutoDistance],yaw=o.self[AutoYaw];
    const auto &f=o.typed.objects[i];
    const bool known=f.state_known;
    float friends=0,enemies=0;
    if(!actor && f.direction_known) {
        // This is a local, tangent-space neighborhood estimate. The physical
        // navigation and capture code still use their native metrics.
        for(unsigned j=0;j<autonomous_actor_rows;++j) {
            const auto &p=o.objects[j];
            if(p[AutoPresent]<=0 || p[AutoVisible]<=0 || !o.typed.objects[j].direction_known) continue;
            const float dx=p[AutoForward]-r[AutoForward],dy=p[AutoRight]-r[AutoRight],dz=p[AutoUp]-r[AutoUp];
            if(dx*dx+dy*dy+dz*dz<100) {
                friends+=flag(p[AutoRelation]>0);
                enemies+=flag(p[AutoRelation]<0);
            }
        }
    }
    const float east=r[AutoForward]*std::sin(yaw)+r[AutoRight]*std::cos(yaw);
    const bool supply=!actor && (kind(r,unsigned(AutonomousKind::Supply)) || kind(r,unsigned(AutonomousKind::Pickup)));
    const bool mission=!actor && (kind(r,unsigned(AutonomousKind::Flag)) || kind(r,unsigned(AutonomousKind::Gate)) ||
                                  kind(r,unsigned(AutonomousKind::Cart)) || kind(r,unsigned(AutonomousKind::Commander)));
    return {flag(actor),flag(r[AutoRelation]<0),flag(r[AutoRelation]>0),known?r[AutoHealthFraction]:0.f,
            std::min(3.f,d/32),d/(d+5),std::min(3.f,d/reach),flag(!actor&&kind(r,site)),flag(!actor&&kind(r,exit_kind)),
            flag(supply),flag(mission),flag(!actor&&known&&r[state+1]>0),flag(!actor&&known&&r[state+2]>0),
            r[AutoOccupied],r[AutoUseEligible],flag(actor?f.current_focus:f.current_goal),
            actor?group_allies:std::min(friends,4.f)/4,std::min(enemies,4.f)/4,
            hp,flag(o.self[AutoAbilityBegin+26]==static_cast<float>(WeaponStyle::Staff) &&
                o.self[AutoResource]>=o.self[AutoAbilityBegin+30]),cue,east/std::max(1.f,d),
            flag(!actor&&known&&r[state+3]>0),flag(known),
            std::min(1.5f,r[AutoHealthCapacity]/140),actor?attack_reach(r[AutoReach],f.capabilities)/24:0.f,
            flag(actor && r[AutoWeaponKind]==float(WeaponStyle::Bow)),
            flag(actor && r[AutoWeaponKind]==float(WeaponStyle::Focus)),
            flag(actor && r[AutoWeaponKind]==float(WeaponStyle::Staff)),
            flag(actor && r[AutoGuardRaised]>.4f),flag(actor && r[AutoStateBegin+12]>0),
            flag(actor && (preparing_attack(r) || r[AutoStateBegin+6]>0))};
}
}

AutonomousOutput predict(const Bank &bank,const AutonomousInput &input,Decision &diag) {
    const auto &o=input.observation;const auto &s=o.self;
    if(input.model!=bank.role || !valid_typed_native_observation(o,bank.role) ||
       !std::ranges::all_of(input.memory,[](float f){return std::isfinite(f);}))
        throw std::invalid_argument("Field input role, object, or memory mismatch");
    diag={};
    const auto &net=bank.weights;
    AutonomousOutput out{};out.typed_clocked=true;
    const float hp=fraction(s[AutoHealth],s[AutoMaxHealth]),stamina=fraction(s[AutoStamina],s[AutoMaxStamina]);
    const float resource=fraction(s[AutoResource],s[AutoMaxResource]),reach=std::max(.25f,s[AutoAbilityBegin+27]);
    const auto group=summarize(o);
    const auto nearby=team::formation(o);
    const float allies=std::min(1.f,group.allies/4),foes=std::min(1.f,group.hostiles/4);
    const Escort escort(o,hp,foes,allies);
    const Recovery recovery(o);
    diag.recovery_active=recovery.active;
    const PublicPosts posts(o);
    const Patrol patrol(o,recovery);
    diag.patrol_active=patrol.active();
    if(patrol.active()) {
        const auto &base=o.objects[patrol.base];
        diag.patrol_reply=base[TeamReply]>0 && base[Peers]>0;
        if(s[CanConsult]>0) {
            diag.consult_bid=patrol.bid(net,o,patrol.base,hp,allies,foes,group.nearest)[2];
            diag.consult_team=diag.consult_bid>0;
        }
    }
    if(posts.active() && s[CanConsult]>0) {
        diag.consult=consult_features(posts,o,group.nearest,hp,allies,foes);
        diag.consult_bid=net.consult(diag.consult)[0];
        diag.consult_team=diag.consult_bid>0;
    }
    const float hurt=flag(s[AutoRecoil]>0 || s[AutoDisabled]>0);
    diag.history=net.history.step({group.left,group.right,flag(foes>0),group.seen_bearing,
                                    flag(allies>0),hurt,hp,1},input.memory,out);
    out.focus_logits.fill(-100);out.goal_logits.fill(-100);
    out.focus_logits.back()=out.goal_logits.back()=0;
    unsigned gate=autonomous_none;
    float post_bid=std::numeric_limits<float>::lowest();
    unsigned selected_post=autonomous_none;
    float winning_attention=0;
    for(unsigned i=0;i<autonomous_objects;++i) {
        const bool goal=i>=autonomous_actor_rows;
        if(!typed_pointer_eligible(o,i,goal) || (!o.typed.objects[i].direction_known &&
            (!goal || o.objects[i][AutoUseEligible]<=0))) continue;
        const auto facts=candidate(o,i,diag.history[0],hp,reach,allies);
        auto scores=net.rank(facts);
        if(!goal && facts[1]>0) scores[0]+=net.priority(facts)[0];
        if((!goal && i<autonomous_actor_rows && facts[1]>0) || (goal && facts[7]>0)) {
            const auto context=team::coordination(o,i,facts,allies,foes);
            scores[goal]+=net.coordination(context)[goal];
            Vec<32> opportunity{};
            if(!goal && nearby.active()) {
                opportunity=team::opportunity(nearby,o.objects[i],facts,context,s[Sneaking],flag(hp<.4f));
                scores[0]+=net.opportunity(opportunity)[0];
            }
            if(!goal && scores[0]>winning_attention) {
                diag.coordination=context;
                diag.opportunity=opportunity;
                winning_attention=scores[0];
            }
        }
        if(goal) {
            const auto context=relay_features(o,i,hp,foes,allies);
            out.goal_logits[i]=scores[1]+relay_scores(net,context)[0];
            if(recovery.active)
                out.goal_logits[i]+=recovery.bid(net,o,i,hp,allies,foes,group.nearest)[0];
            if(patrol.active())
                out.goal_logits[i]+=patrol.bid(net,o,i,hp,allies,foes,group.nearest)[0];
            if(s[GateSlot]==float(i+1) && o.typed.objects[i].state_known &&
               kind(o.objects[i],unsigned(AutonomousKind::Gate)) && o.objects[i][AutoRelation]>0) {
                gate=i;
                diag.departure=departure_features(o,stamina,allies);
                diag.departure_bids=net.departure(diag.departure);
                out.goal_logits[i]=20.f*diag.departure_bids[0];
            }
            if(escort.active()) {
                const auto x=escort.goal(o,i,context);
                if(x[0])out.goal_logits[i]+=net.escort(x)[1];
            }
            if(posts.active() && posts.mapped(o,i)) {
                const auto features=posts.features(o,i,out.goal_logits[i],group.nearest,hp,allies,foes);
                const auto bid=net.dispatch(features);
                out.goal_logits[i]+=12*bid[0];
                Vec<48> report{};
                Vec<4> changes{};
                if(o.objects[i][TeamReply]>0 && o.objects[i][Peers]>0) {
                    report=balance_features(o,i,features);
                    changes=net.balance(report);
                    out.goal_logits[i]+=12*changes[0];
                }
                if(out.goal_logits[i]>post_bid) {
                    post_bid=out.goal_logits[i];selected_post=i;
                    diag.dispatch=features;diag.dispatch_bids=bid;
                    diag.balance=report;diag.balance_bids=changes;
                }
            }
        } else {
            if(escort.active()) {
                const auto x=escort.actor(o,i);
                if(x[0])scores[0]+=net.escort(x)[0];
            }
            out.focus_logits[i]=scores[0];
        }
    }
    diag.focus=best(out.focus_logits);diag.goal=best(out.goal_logits);
    const bool seen=diag.focus!=autonomous_none,goal=diag.goal!=autonomous_none;
    constexpr Row none{};
    const auto &a=seen?o.objects[diag.focus]:none;
    const auto &g=goal?o.objects[diag.goal]:none;
    const float d=a[AutoDistance],gd=g[AutoDistance],ratio=d/reach,patient=flag(a[AutoRelation]>0);
    const float mounted=flag(s[AutoMounted]>0),casting=flag(s[AutoMountCasting]>0),alert=diag.history[1];
    const float current=flag(goal && o.typed.objects[diag.goal].current_goal);
    const float available=g[AutoUseEligible];
    const auto vicinity=goal?candidate(o,diag.goal,diag.history[0],hp,reach,allies):Vec<32>{};
    const float target_speed=seen && o.typed.objects[diag.focus].velocity_known?
        std::hypot(a[AutoObjectVelocityForward],a[AutoObjectVelocityRight]):0.f;
    const float gap=std::hypot(a[AutoForward]-g[AutoForward],a[AutoRight]-g[AutoRight]);
    const float dangerous_reach=seen?attack_reach(a[AutoReach],o.typed.objects[diag.focus].capabilities):0.f;
    const float windup=flag(preparing_attack(a));
    // The ranker sees the object's relation for every kind. In the planner,
    // columns 8 and 23..25 describe the state of a control site exclusively.
    // A friendly Exit is not an owned post, including at interaction range.
    const bool control=goal && kind(g,site);
    const bool known_site=control && o.typed.objects[diag.goal].state_known;
    // The plan learns whether the trip is still in progress. A retained
    // pointer may outlive its successful interaction. Only recognize a
    // receipt on its own subject. Posts can still need channeling after
    // accepting Use. Routing continues to bind the actual retained goal.
    const bool used_here=goal && !control && o.typed.objects[diag.goal].current_focus &&
        (o.typed.self.accepted&(1u<<AutoUse));
    const float pending_trip=used_here?0.f:current;
    diag.planning={flag(seen),std::min(4.f,ratio),d/32,patient,a[AutoHealthFraction],
        flag(goal),flag(control),flag(kind(g,exit_kind)),known_site?g[state+2]:0.f,gd/(gd+2),pending_trip,available,hp,foes,allies,mounted,
        casting,hurt,alert,flag(allies>foes),
        std::min(1.f,group.nearest/32),vicinity[16],vicinity[17],flag(known_site && g[AutoRelation]>0),
        flag(known_site && g[AutoRelation]<0),known_site?g[state+6]:0.f,dangerous_reach/24,windup,target_speed/8,
        std::min(1.f,group.near_foes/4),std::min(1.f,group.near_friends/4),
        seen && goal?std::min(1.f,gap/32):0.f,flag(s[AutoAbilityBegin+35]>0),
        flag(a[AutoStateBegin+6]>0),flag(s[HasEvidence]>0),std::min(1.f,gd/32)};
    diag.modes=net.plan(diag.planning);
    const bool departing=goal && gate==diag.goal;
    const bool assigned=goal && selected_post==diag.goal;
    if(assigned)diag.modes[2]+=8*(diag.dispatch_bids[1]+diag.balance_bids[1]);
    if(departing)diag.modes[2]+=16.f*diag.departure_bids[1];
    if(goal) {
        diag.relay=relay_features(o,diag.goal,hp,foes,allies);
        diag.relay_bids=relay_scores(net,diag.relay);
        diag.modes[2]+=diag.relay_bids[1];
        if(recovery.active) {
            diag.recovery_bids=recovery.bid(net,o,diag.goal,hp,allies,foes,group.nearest);
            diag.modes[2]+=diag.recovery_bids[1];
        }
        if(patrol.active()) {
            diag.patrol_bids=patrol.bid(net,o,diag.goal,hp,allies,foes,group.nearest);
            diag.modes[2]+=diag.patrol_bids[1];
        }
        if(escort.active()) {
            const auto target=escort.actor(o,diag.focus);
            diag.escort=escort.goal(o,diag.goal,diag.relay);
            if(target[0])diag.escort_bids[0]=net.escort(target)[0];
            if(diag.escort[0]) {
                diag.escort_bids[1]=net.escort(diag.escort)[1];
                Escort::plan(diag.escort,target,diag.planning);
                if(seen) {
                    diag.escort_bids[2]=net.escort(diag.escort)[2];
                    diag.modes[2]+=diag.escort_bids[2];
                }
            }
        }
    }
    if(seen && goal) {
        diag.tactics=team::tactics(diag.planning);
        diag.strategy=team::strategy(o,diag.planning);
        diag.modes[2]+=net.tactics(diag.tactics)[0]+net.strategy(diag.strategy)[0];
        if(diag.planning[6] && (nearby.active() || (nearby.friends>0 && input.memory[team::Pressure]>.1f))) {
            diag.commitment=team::commitment(nearby,o,input.memory,diag);
            diag.modes[2]+=net.commitment(diag.commitment)[0];
        }
    }
    if(!seen) diag.modes[1]=std::numeric_limits<float>::lowest();
    if(!goal) diag.modes[2]=std::numeric_limits<float>::lowest();
    diag.plan=best(diag.modes);
    team::remember_plan(nearby,diag.plan,input.memory,out.memory);
    diag.scans=net.scan({flag(seen),d/32,foes,allies,flag(goal),s[Radius]/160,
        std::min(1.f,s[Admitted]/5),std::min(1.f,s[Confirmed]/6),alert,hurt,angle(a)/pi,s[SweepCost]});
    if(s[SearchReady]==1) diag.sweep=static_cast<Sweep>(best(diag.scans));
    if(s[ProbeReady]==1) {
        const bool actor=seen && diag.focus<autonomous_actor_rows && a[AutoVisible]>0;
        diag.probing={flag(actor),patient,d/32,a[AutoHealthFraction],current,std::min(gd,72.f)/32,flag(diag.plan==2),
            flag(!s[AutoTerrainBegin+1]),s[AutoAbilityBegin+37],hurt,windup,s[CanFloor],
            s[CanRoute],s[CanView],s[PreviousProbe]/5,foes,allies,hp,alert,flag(goal)};
        diag.probes=net.probe(diag.probing);
        const bool eligible[]={true,actor,actor && a[AutoRelation]<0,s[CanFloor]>0,
            s[CanRoute]>0 && current>0,s[CanView]>0};
        static_assert(std::size(eligible)==static_cast<unsigned>(SenseKind::Count));
        for(unsigned i=0;i<diag.probes.size();++i)
            if(!eligible[i]) diag.probes[i]=std::numeric_limits<float>::lowest();
        std::copy_n(eligible,diag.probes.size(),diag.probe_eligible.begin());
        diag.probe=static_cast<SenseKind>(best(diag.probes));
        if(diag.probe==SenseKind::Cover || diag.probe==SenseKind::Effects)diag.queried=diag.focus;
        // An inspection can be useful even when its subject is not our
        // current combat target. Score independent bids against retaining
        // the normal query above. A zero extension is an exact no-op.
        const auto ready=flag(typed_request_mask(o)&(1u<<AutoBothBumpers));
        for(unsigned i=0;i<autonomous_actor_rows;++i) {
            const auto &r=o.objects[i];
            if(!typed_pointer_eligible(o,i,false) || !o.typed.objects[i].direction_known ||
               r[AutoVisible]<=0 || !r[AutoRelation])continue;
            const bool hostile=r[AutoRelation]<0;
            const auto distance=r[AutoDistance];
            const Vec<16> features{flag(!hostile),flag(hostile),r[AutoHealthFraction],
                std::min(2.f,distance/16),flag(distance<=reach),flag(i==diag.focus),
                r[InspectedEffects],r[InspectedCover],ready,flag(preparing_attack(r)),
                flag(r[AutoStateBegin+6]>0),foes,allies,hurt,flag(diag.plan==2),hp};
            const auto bids=net.survey(features);
            constexpr std::array kinds{SenseKind::Effects,SenseKind::Cover};
            for(unsigned k=0;k<kinds.size();++k) {
                if(kinds[k]==SenseKind::Cover && !hostile)continue;
                diag.probe_eligible[unsigned(kinds[k])]=true;
                if(!std::isfinite(bids[k]))throw std::runtime_error("Invalid inspection score");
                if(bids[k]<=diag.survey_score)continue;
                diag.survey=features;diag.survey_score=bids[k];
                diag.probe=kinds[k];diag.queried=i;
            }
        }
    }

    if(diag.plan==2 && departing) {
        const auto &motion=diag.departure_bids;
        out.heads[0]={motion[2],motion[3]};
        // The departure lesson labels a route and a local steering
        // command as alternatives. Do not add the continuous readout's
        // residual error to every stride on a requested departure route.
        if(motion[7]<=0)out.heads[1]={motion[4],motion[5]};
        out.request_logits.fill(-16.f);
        out.request_logits[AutoSprint]=motion[6]*8;
        out.request_logits[AutoFollowRoute]=motion[7]*8;
    } else if(diag.plan==1) {
        const float yaw=angle(a),pitch=s[AutoPitch];
        const float up=std::atan2(a[AutoUp],std::hypot(a[AutoForward],a[AutoRight]));
        const float velocity=o.typed.objects[diag.focus].velocity_known?.125f:0.f;
        diag.tracking={yaw,std::sin(yaw),std::cos(yaw),up,pitch,d/24,1/(1+d),velocity*a[AutoObjectVelocityForward],
                       velocity*a[AutoObjectVelocityRight],velocity*a[AutoObjectVelocityUp],std::sin(pitch),std::cos(pitch)};
        const auto aim=net.track(diag.tracking);
        out.heads[0]={aim[0],aim[1]};
        const float drawing=flag((o.trigger_mask&(1U<<AutoRelease))!=0);
        const float matched=flag(s[ReplySlot]==float(diag.focus+1) && s[ReplyStatus]>0);
        const float bearing=a[AutoFacingYaw]-yaw;
        const auto button=[&](AutonomousTrigger trigger){return flag(o.trigger_mask&(1u<<trigger));};
        const float closing=-(std::cos(yaw)*a[AutoObjectVelocityForward]+std::sin(yaw)*a[AutoObjectVelocityRight])*velocity;
        diag.fighting={std::min(5.f,ratio),d/24,1/(1+d),std::sin(yaw),std::cos(yaw),
            std::abs(std::tanh(aim[0])),std::abs(std::tanh(aim[1])),hp,stamina,resource,patient,a[AutoHealthFraction],
            drawing,drawing*std::min(1.38f,s[AutoDraw]),mounted,hurt,windup,s[Sneaking],s[ChargeReady],foes,allies,
            std::cos(bearing),std::sin(bearing),s[AutoGrounded],s[WardActive],velocity*a[AutoObjectVelocityRight],
            flag(hurt || foes>.25f || a[AutoStateBegin+9]>0),yaw,
            matched*s[CoverLeft],matched*s[CoverRight],matched*s[CoverHere],s[Exposed],
            matched*s[Negative],matched*s[Positive],flag(o.typed.self.accepted&(1u<<AutoSprint)),flag(s[AutoAbilityBegin+35]>0),
            button(AutoRightBumper),button(AutoLeftBumper),button(AutoBothBumpers),button(AutoPrimary),
            std::clamp(s[AutoAbilityBegin+24],0.f,1.5f),std::clamp(a[AutoStateBegin+3],0.f,1.5f),
            dangerous_reach/24,flag(a[AutoGuardRaised]>.4f),closing,std::min(group.nearest/24,1.f),
            std::sin(group.seen_bearing*pi),flag(o.weapon_mask&(1u<<unsigned(Intent::Sneak)))};
        const auto action=net.fight(diag.fighting);
        std::copy(diag.fighting.begin(),diag.fighting.end(),diag.pressure.begin());
        const float moving=std::hypot(a[AutoObjectVelocityForward],a[AutoObjectVelocityRight])*velocity;
        const float wielding=flag(dangerous_reach>.1f && !patient);
        const float shooting=flag(dangerous_reach>5.f && !patient);
        for(unsigned i=0;i<2;++i) {
            const float phase=out.memory[out.memory.size()-2+i]*(2*pi);
            const float sine=std::sin(phase),cosine=std::cos(phase);
            diag.pressure[48+2*i]=sine;diag.pressure[49+2*i]=cosine;
            diag.pressure[56+2*i]=shooting*sine;diag.pressure[57+2*i]=shooting*cosine;
        }
        diag.pressure[52]=wielding;diag.pressure[53]=shooting;
        diag.pressure[54]=flag(a[AutoStateBegin+6]>0);diag.pressure[55]=moving;
        diag.pressure[60]=s[AutoVelocityForward]/8;diag.pressure[61]=s[AutoVelocityRight]/8;
        diag.pressure[62]=s[AutoGuard];diag.pressure[63]=s[AutoAbilityBegin+35];
        auto delta=net.response(diag.pressure);
        diag.maneuver=team::maneuver(a,diag,reach,button(AutoPrimary)>0);
        const auto adjustment=net.maneuver(diag.maneuver);
        for(unsigned i=0;i<delta.size();++i)delta[i]+=adjustment[i];
        diag.pursuit=team::pursuit(diag);
        const auto pursue=net.pursuit(diag.pursuit);
        for(unsigned i=0;i<delta.size();++i)delta[i]+=pursue[i];
        diag.trajectory=team::trajectory(o,diag);
        const auto correction=net.trajectory(diag.trajectory);
        for(unsigned i=0;i<2;++i)delta[i]+=correction[i];
        diag.adaptation=team::adaptation(a,diag,velocity>0);
        const auto update=net.adaptation(diag.adaptation);
        for(unsigned i=0;i<delta.size();++i)delta[i]+=update[i];
        if(nearby.active()) {
            team::spacing(nearby,o,a,input.memory,diag);
            const auto shift=net.formation(diag.formation);
            const auto response=net.posture(diag.posture);
            for(unsigned i=0;i<2;++i)delta[2+i]+=shift[i];
            for(unsigned i=0;i<delta.size();++i)delta[i]+=response[i];
        } else if(wielding && nearby.armed>0 && a[AutoVisible] && o.typed.objects[diag.focus].state_known) {
            // A locally isolated encounter, including the last phase of a
            // team fight. Equipment is available only on a visible actor.
            diag.equipment=team::evidence(a,o.typed.objects[diag.focus].capabilities);
            diag.exchange=team::exchange_facts(diag);
            const auto response=net.exchange(team::exchange(diag.equipment,diag.exchange));
            for(unsigned i=0;i<delta.size();++i)delta[i]+=response[i];
        }
        out.heads[1]={action[0]+delta[2],action[1]+delta[3]};
        if(nearby.armed>0 && nearby.friends>0 && !patient)
            support::adjust(net,o,diag,out.heads[1]);
        diag.stabilize=team::stabilization(o,diag,out.heads[1]);
        const auto correction_for_move=net.stabilize(diag.stabilize);
        out.heads[0]={aim[0]+delta[0]+correction_for_move[0],aim[1]+delta[1]+correction_for_move[1]};
        for(unsigned i=0;i<typed_requests;++i)out.request_logits[i]=action[2+i]+delta[4+i];
    } else {
        const bool travel=diag.plan==2;
        const float bearing=angle(g);
        const float speed=std::hypot(s[AutoVelocityForward],s[AutoVelocityRight]);
        const float present=flag(travel);
        const bool heard=!travel && s[HasEvidence]>0 && (!group.remembered || s[EvidenceAge]<group.age);
        const float cue_distance=heard?std::hypot(s[EvidenceForward],s[EvidenceRight]):group.old_distance;
        const float cue_bearing=heard?std::atan2(s[EvidenceRight],s[EvidenceForward]):group.old_bearing;
        const bool clue=!travel && (heard || group.remembered);
        // Travel was fit on walks up to 61 m and route replies up to 87 m.
        // Use an in-range long trip for the motor policy on a large map.
        // Keep the actual object, bearing, use radius, route and position.
        diag.traveling={present,present*std::min(gd,54.f)/32,1/(1+present*gd),present*bearing,present*std::sin(bearing),
            present*std::cos(bearing),s[AutoPitch],available*present,mounted,casting,s[AutoMountAvailable],speed/8,stamina,
            s[AutoAbilityBegin+37],s[AutoAbilityBegin+38],flag(!s[AutoTerrainBegin+1]),
            flag((o.typed.self.requested&(1U<<AutoUse)) && !s[AutoContextBegin+1]),
            flag(!travel&&group.remembered),travel?0.f:group.old_bearing,flag(seen && d<10),
            current*std::min(s[RouteLength],76.f)/48,current*s[Detour],current*s[NoRoute],s[NoFloor],s[Exposed],
            std::min(2.f,present*gd/std::max(.25f,g[AutoRadius])),
            flag(clue),clue?std::min(2.f,cue_distance/32):0.f,clue?cue_bearing:0.f,
            clue?std::min(1.f,(heard?s[EvidenceAge]:group.age)/4):0.f,
            flag(heard),heard?s[Suspicion]:0.f};
        auto action=net.travel(diag.traveling);
        if(travel) {
            action[4+AutoMount]+=diag.relay_bids[2];
            action[4+AutoUse]+=diag.relay_bids[3];
            if(assigned) {
                action[4+AutoUse]+=16*diag.dispatch_bids[2];
                action[4+AutoFollowRoute]+=8*diag.dispatch_bids[3];
                action[4+AutoFollowRoute]+=16*diag.balance_bids[2];
                action[4+AutoMount]+=16*diag.balance_bids[3];
            }
        }
        diag.navigation=team::navigation(o,diag);
        const auto change=net.navigation(diag.navigation);
        for(unsigned i=0;i<action.size();++i)action[i]+=change[i];
        out.heads[0]={action[0],action[1]};out.heads[1]={action[2],action[3]};
        std::copy_n(action.begin()+4,typed_requests,out.request_logits.begin());
        if(travel && goal && available && typed_pointer_eligible(o,diag.goal,false)) {
            // A request to interact binds to the selected goal, including
            // when the retained goal is due for replacement at this decision.
            out.focus_logits.fill(-100);out.focus_logits.back()=0;out.focus_logits[diag.goal]=out.goal_logits[diag.goal];
            diag.focus=diag.goal;
        }
    }
    if(diag.plan!=2) {
        // Release the route on the next native goal boundary. A combat
        // pursuit otherwise re-selects the same Exit each time it steps away.
        out.goal_logits.fill(-100);out.goal_logits.back()=0;diag.goal=autonomous_none;
        choose_skill(net,o,out,diag);
        release_aim(net,o,out,diag);
    }
    if(posts.active() || detour::flag_trip(diag)) {
        detour::adjust(net,input,out,diag);
        footing::adjust(net,input,out,diag);
    }
    attention::choose(net,o,diag,hp,hurt);
    for(unsigned i=0;i<autonomous_triggers;++i) out.heads[2+autonomous_weapons+i]={out.request_logits[i],0};
    if(!finite_typed_output(out) || !std::isfinite(diag.consult_bid) ||
       !std::ranges::all_of(diag.balance_bids,[](float v){return std::isfinite(v);}) ||
       !std::ranges::all_of(diag.scans,[](float v){return std::isfinite(v);}) ||
       !std::ranges::all_of(diag.probes,[](float v){return std::isfinite(v);}))
        throw std::runtime_error("Invalid Field model output");
    return out;
}
} // namespace curved::combat_ai::field
