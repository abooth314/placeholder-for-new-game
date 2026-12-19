#include "ai/field_policy.hpp"
#include "ai/field_facts.hpp"
#include "ai/field_attention.hpp"
#include "ai/field_support.hpp"
#include "ai/field_movement.hpp"
#include "ai/field_release.hpp"
#include "ai/field_formation.hpp"
#include "ai/field_exchange.hpp"
#include "ai/field_relay.hpp"
#include "ai/field_escort.hpp"
#include "ai/field_detour.hpp"
#include "ai/field_footing.hpp"
#include "ai/field_recovery.hpp"
#include "ai/field_patrol.hpp"
#include "ai/typed_io.hpp"
#include "sim/field_feedback.hpp"
#include "sim/field_floor.hpp"
#include "sim/field_motion.hpp"
#include "sim/autonomous_objectives.hpp"
#include "sim/world.hpp"
#include "modes/pack_match.hpp"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <sstream>
#include <thread>
#include <stdexcept>

namespace {
namespace ai=curved::combat_ai;
namespace net=ai::field;
unsigned checks=0;
void require(bool ok, const char *msg) {
    ++checks;
    if(!ok) throw std::runtime_error(msg);
}
template<class F> void rejects(F fn, const char *msg) {
    try { fn(); } catch(const std::exception &) { require(true,msg); return; }
    require(false,msg);
}
constexpr unsigned role=1, slot=13;
constexpr std::uint64_t pilot=0x1234567800000002ull, enemy=0x3456789000000003ull;
std::shared_ptr<net::Bank> create(unsigned r) {
    auto model=std::make_shared<net::Bank>();
    model->role=r;model->seed=257+r;
    auto &w=model->weights;
    w.history.cells[0].bias[24]=3;
    w.history.cells[0].bias[25]=-4;
    w.rank.out.bias={4,2};
    w.plan.out.bias={-4,8,1};
    w.scan.out.bias[unsigned(net::Sweep::Regional)]=2;
    w.probe.out.bias[unsigned(ai::SenseKind::Cover)]=5;
    w.fight.out.bias[2+ai::AutoPrimary]=38;
    w.fight.out.bias[2+ai::AutoMount]=44;
    w.fight.out.bias[2+ai::AutoJump]=-21;
    w.track.out.bias={.6f,-.3f};
    w.response.weights[2][52]=1;
    w.response.weights[3][53]=-.6f;
    model->digest=net::parameter_digest(w);
    return model;
}
net::Roster roster() {
    net::Roster banks{};
    for(auto r:net::roles)banks[r]=create(r);
    return banks;
}
ai::Sample sample() {
    ai::Sample s{};
    s.input.model=role;s.actor=pilot;s.faction=0;
    s.autonomous_ids[slot]=enemy;s.sense_contacts[2]=enemy;
    auto &o=s.autonomous_observation;
    o.typed.self.valid=1;
    o.self[ai::AutoClass]=role;
    o.self[ai::AutoHealth]=o.self[ai::AutoMaxHealth]=72;
    o.self[ai::AutoAbilityBegin+27]=24;
    o.self[net::SearchReady]=o.self[net::ProbeReady]=1;
    auto &row=o.objects[slot];
    auto &facts=o.typed.objects[slot];
    facts.valid=facts.actor=facts.state_known=facts.direction_known=1;
    facts.capabilities=unsigned(curved::Capability::Projectile);
    facts.identity=enemy;
    row[ai::AutoPresent]=row[ai::AutoVisible]=row[ai::AutoFocusEligible]=1;
    row[ai::AutoReach]=row[ai::AutoDistance]=row[ai::AutoForward]=12;
    row[ai::AutoRelation]=-1;
    o.trigger_mask=1u<<ai::AutoPrimary;
    o.weapon_mask=1u<<unsigned(ai::Intent::Primary);
    return s;
}
void files() {
    auto model=create(role);
    const auto encode=[&] {
        struct Header { char magic[8];std::uint32_t version,role,seed,floats;std::uint64_t check; };
        Header header{{},net::version,role,model->seed,sizeof(net::Weights)/4,net::parameter_digest(model->weights)};
        static_assert(sizeof(header)==32);
        std::memcpy(header.magic,"AHFIELD1",8);
        std::string bytes(reinterpret_cast<char *>(&header),sizeof(header));
        bytes.append(reinterpret_cast<char *>(&model->weights),sizeof(model->weights));
        return bytes;
    };
    const auto load=[](const std::string &bytes,unsigned index=role) {
        std::istringstream f(bytes,std::ios::binary);
        return net::Bank::read(f,index);
    };
    auto valid=encode();
    const auto restored=load(valid);
    require(restored->digest==model->digest && restored->seed==model->seed &&
        std::memcmp(&restored->weights,&model->weights,sizeof(model->weights))==0,"Float order or identity changed");
    rejects([&]{load(valid,2);},"Wrong role");
    rejects([&]{load(valid,4);},"Siege index is not a fighter bank");
    for(unsigned offset:{0u,8u,20u,24u,32u,unsigned(valid.size()-1)}) {
        auto mutated=valid;mutated[offset]^=1;
        rejects([&]{load(mutated);},"Header or payload corruption accepted");
    }
    rejects([&]{load(valid.substr(0,valid.size()-1));},"Truncated weights");
    rejects([&]{load(valid+"!");},"Trailing weights");
    for(float f:{65.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
        model->weights.response.bias.back()=f;
        rejects([&]{load(encode());},"Invalid, rehashed value accepted");
    }
    auto missing=roster();missing[role].reset();
    rejects([&]{net::Frozen f(missing);},"Incomplete roster admitted");
}
void epoch_pose() {
    using namespace curved;
    h3::Space space;
    auto actor=std::make_unique<Actor>();
    const auto pose=[&](unsigned generation,unsigned serial) {
        actor->handle={std::uint64_t(generation)<<32|serial,1,generation};
        const auto mesh=actor_mesh_pose(space,*actor,WeaponStyle::Blade,h3::origin(),0.,.25,0.,3.);
        return mesh_part_pose(mesh,space.frame(mesh.position),ArrowPart::Body).lift;
    };
    const auto first=pose(1,19);
    require(first==pose(6,19) && first==pose(10,19),"A previous match moved a fresh body's hit geometry");
    require(first!=pose(1,20),"Distinct spawn phases collapsed");
}
void recovery() {
    using namespace curved;
    auto bank=create(role);
    auto in=std::make_unique<ai::AutonomousInput>();
    auto &o=in->observation;
    const unsigned home=ai::autonomous_actor_rows,away=home+1,flag=home+2,runner=home+3;
    for(auto i:{home,away,flag,runner}) {
        auto &m=o.typed.objects[i];
        m.valid=m.direction_known=m.state_known=1;
        m.knowledge=unsigned(i==runner?AutonomousKnowledge::Local:AutonomousKnowledge::Public);
        m.fine_kind=unsigned(i==flag?AutonomousKind::Flag:i==runner?AutonomousKind::Carrier:AutonomousKind::Stand);
        auto &r=o.objects[i];
        r[ai::AutoPresent]=1;
        r[ai::AutoRelation]=(i==home || i==flag)?1:-1;
        r[ai::AutoStateBegin+m.fine_kind]=1;
        r[ai::typed_scene_state+3]=i==runner || i==flag;
    }
    auto &networks=bank->weights;
    networks.recovery={};
    auto bid=[&](unsigned i){return net::Recovery(o).bid(networks,o,i,1,0,0,20)[0];};
    require(net::Recovery(o).active && !net::Recovery(o).seen && !bid(away),"Zero recovery changed stand score");
    networks.recovery.weights[0][0]=1;
    networks.recovery.weights[0][2]=2;
    require(bid(away)==20 && !bid(home) && !bid(runner),"Hidden thief leaked into recovery targets");
    o.objects[runner][ai::AutoVisible]=1;
    require(net::Recovery(o).seen && bid(runner)==40,"Fresh thief sighting ignored");
    for(unsigned t=1;t<autonomous_scene_period;++t) {
        for(auto i:{home,away,flag,runner})o.objects[i][ai::AutoAge]=float(t*limits::step);
        require(net::Recovery(o).active && bid(away)==20 && bid(runner)==40,
                "Flag information flickered off before the next observation");
    }
    o.objects[runner][ai::AutoVisible]=0;
    require(!net::Recovery(o).seen && !bid(runner),"An unobserved thief became a live contact");
    o.objects[runner][ai::AutoVisible]=1;
    o.objects[runner][ai::AutoAge]=float(autonomous_scene_period*limits::step);
    require(!net::Recovery(o).seen && !bid(runner),"Expired thief sighting accepted at the refresh boundary");
    o.objects[runner][ai::AutoAge]=1;
    require(!net::Recovery(o).seen && !bid(runner),"Stale location used as a live theft sighting");
    o.typed.objects[flag].state_known=0;
    require(!net::Recovery(o).active && !bid(away),"Unknown flag state activated recovery");
    o.typed.objects[flag].state_known=1;
    o.objects[flag][ai::typed_scene_state+3]=0;
    require(!net::Recovery(o).active && !bid(away),"Home flag triggered interception");
    networks.patrol={};
    const auto vote=[&](unsigned i){
        return net::Patrol(o,net::Recovery(o)).bid(networks,o,i,1,0,0,20);
    };
    require(vote(home)==net::Vec<3>{},"Silent patrol changed an existing roster");
    networks.patrol.weights[0][27]=1; // home * priority
    networks.patrol.weights[1][3]=1;
    networks.patrol.weights[2][0]=1;
    o.self[ai::AutoLifeSeedReal]=.5f;
    require(vote(home)==net::Vec<3>{0,0,1} && vote(away)==net::Vec<3>{},"Missing peer invented a guard");
    auto &b=o.objects[home];
    b[net::Peers]=3;b[net::Earlier]=0;b[net::TeamReply]=1;
    require(vote(home)[0]==4,"Stand reply did not change a guard preference");
    b[net::ReplyAge]=1.1f;
    require(vote(home)==net::Vec<3>{0,0,1},"Stale stand reply used");
    b[net::ReplyAge]=0;b[net::Peers]=0;
    require(vote(home)==net::Vec<3>{0,0,1},"The only runner assigned itself guard duty");
    b[net::Peers]=3;
    o.objects[runner][ai::AutoRelation]=1;
    o.objects[runner][ai::AutoAge]=0;
    require(!vote(runner)[1],"Private carrier position leaked");
    o.typed.objects[runner].knowledge=unsigned(AutonomousKnowledge::Public);
    require(vote(runner)[1]==12,"Missing friendly escort");
    o.typed.objects[runner].state_known=0;
    require(!vote(runner)[1],"Dead escort link remained active");
    o.typed.objects[away].state_known=0;
    require(vote(home)==net::Vec<3>{},"Single stand triggered guard census");
    o.typed.objects[away].state_known=1;
    o.self[ai::AutoContextBegin+5]=1;
    require(vote(home)==net::Vec<3>{},"Patrol overrode delivery");
}
void footing() {
    namespace ft=net::footing;
    auto bank=create(role);
    auto &w=bank->weights.footing;
    w={};
    auto in=std::make_unique<ai::AutonomousInput>();
    auto &s=in->observation.self;
    in->observation.trigger_mask&=~(1u<<ai::AutoRelease);
    s[net::GateOpen]=s[ai::AutoLastMoveForward]=s[ai::AutoCommandAccepted]=1;
    const auto step=[&](bool budget=true) {
        ai::AutonomousOutput out{};
        net::Decision d{};
        d.plan=2;d.planning[35]=1;
        d.probe_eligible[unsigned(ai::SenseKind::Floor)]=budget;
        ft::adjust(bank->weights,*in,out,d);
        in->memory=out.memory;
        return std::pair{out,d};
    };
    for(unsigned j=0;j<=ft::patience;++j)
        require(!step().second.requested_footing,"A silent head requested a floor survey");
    w.bias[0]=1;
    w.weights[1][4]=2;w.weights[1][5]=1;
    w.weights[2][0]=w.weights[3][1]=1;
    w.bias[5]=-1;
    in->memory={};
    for(unsigned j=1;j<ft::patience;++j)
        require(!step().second.requested_footing,"A brief wait triggered a floor survey");
    require(!step(false).second.requested_footing,"A floor survey bypassed the request budget");
    const auto query=step().second;
    require(query.requested_footing && query.probe==ai::SenseKind::Floor &&
            query.queried==ai::autonomous_none && !query.steered,"Missing floor request");
    const auto pending=in->memory;
    s[net::footing_near]=s[net::footing_near+2]=s[net::footing_far+2]=1;
    require(!step(false).second.steered,"Old floor values were reused without a reply");
    s[net::footing_sample]=1;
    require(!step(false).second.steered,"An unrelated floor reply generated a turn");
    in->memory=pending;
    const auto [side,d]=step(false);
    require(d.steered && !d.requested_footing && side.heads[1].imag()>.99f &&
            std::abs(side.heads[1].real())<.01f && side.request_logits[ai::AutoFollowRoute]<0,
            "Did not use the longer right-side opening");
    s[net::footing_sample]=0;
    s[ai::AutoMeasuredYaw]=std::numbers::pi_v<float>/2;
    const auto [straight,line]=step(false);
    require(line.steered && straight.heads[1].real()>.99f && std::abs(straight.heads[1].imag())<.01f,
            "Floor correction rotated with the camera");
    s[ai::AutoMeasuredYaw]=0;
    const auto active=in->memory;
    for(unsigned j=2;j<ft::duration;++j)require(step().second.steered,"Early steering expiry");
    require(!step().second.steered,"Unbounded floor correction");
    for(const auto lock:{ai::AutoDisabled,ai::AutoWindup,ai::AutoMountCasting}) {
        in->memory=active;
        s[lock]=1;
        require(!step().second.steered,"Steering interfered with a locked action");
        s[lock]=0;
    }
    in->memory=pending;
    s[net::footing_sample]=1;
    s[ai::AutoMeasuredForward]=.3f;
    require(!step().second.steered,"Floor reply diverted an actor already moving");
    s[net::GateOpen]=0;s[ai::AutoMeasuredForward]=0;
    net::Decision flags{};
    flags.plan=2;flags.planning[35]=1;
    require(!net::detour::can_adjust(in->observation,flags),"Idle deployment started a detour");
    flags.patrol_active=true;
    require(net::detour::can_adjust(in->observation,flags),"A flag patrol could not recover its footing");
    flags.patrol_active=false;flags.relay[10]=flags.relay[21]=1;
    require(net::detour::can_adjust(in->observation,flags),"A flag carrier could not recover its footing");
    flags.planning[11]=1;
    require(!net::detour::can_adjust(in->observation,flags),"Trip correction interrupted an interaction");
}

void detours() {
    namespace dt=net::detour;
    auto bank=create(role);
    auto &b=bank->weights.detour.bias;
    b[0]=-.75f;b[1]=.625f;b[2]=1;b[3]=-1;b[7]=1;
    auto in=std::make_unique<ai::AutonomousInput>();
    auto &self=in->observation.self;
    in->observation.trigger_mask &= ~(1u<<ai::AutoRelease);
    self[net::GateOpen]=self[ai::AutoLastMoveForward]=self[ai::AutoCommandAccepted]=1;
    const auto step=[&](bool probe=true) {
        ai::AutonomousOutput out{};
        net::Decision d{};
        d.plan=2;d.planning[35]=1;
        d.probe_eligible[unsigned(ai::SenseKind::Floor)]=probe;
        dt::adjust(bank->weights,*in,out,d);
        in->memory=out.memory;
        return std::pair{out,d};
    };
    for(unsigned j=1;j<dt::patience;++j)
        require(step().second.detour.back()==0,"A brief wait triggered a detour");
    const auto [motion,d]=step();
    std::cout<<"Detour effort "<<motion.memory[dt::Effort]<<" remaining "<<motion.memory[dt::Remaining]
             <<" motion "<<motion.heads[1]<<" jump "<<motion.request_logits[ai::AutoJump]
             <<" follow "<<motion.request_logits[ai::AutoFollowRoute]<<" probe "<<int(d.probe)
             <<" tail "<<d.detour.back()<<'\n';
    require(d.detour.back()==1 && d.probe==ai::SenseKind::Floor && d.queried==ai::autonomous_none &&
            motion.heads[1]==std::complex<float>(-.75f,.625f) &&
            motion.request_logits[ai::AutoJump]>0 && motion.request_logits[ai::AutoFollowRoute]<0,
            "Persistent blocked input lost its motion, jump, route or floor bids");
    self[ai::AutoMeasuredForward]=.3f;
    for(int j=0;j<7;++j) {
        const auto turn=step(false).second;
        require(turn.detour.back()==1 && turn.probe==ai::SenseKind::None,
                "Detour ended early or bypassed the probe budget");
    }
    require(step().second.detour.back()==0,"An escape correction ran indefinitely");
    self[ai::AutoMeasuredForward]=0;
    for(auto locked:{ai::AutoDisabled,ai::AutoMountCasting,ai::AutoWindup}) {
        self[locked]=1;
        for(int j=0;j<10;++j)require(step().second.detour.back()==0,"Forced stillness triggered corrections");
        self[locked]=0;
    }
    self[ai::AutoCommandAccepted]=0;
    for(int j=0;j<12;++j)require(step().second.detour.back()==0,"A refused command counted as blocked travel");
    self[ai::AutoCommandAccepted]=1;
    in->observation.trigger_mask |= 1u<<ai::AutoRelease;
    for(int j=0;j<8;++j)require(step().second.detour.back()==0,"A held attack counted as blocked travel");
}
void physical() {
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    in.observation=sample().autonomous_observation;
    net::Decision d;
    const auto out=net::predict(*bank,in,d);
    require(d.focus==slot && d.plan==1 && d.goal==ai::autonomous_none,"Wrong actor slot or plan");
    require(d.sweep==net::Sweep::Regional && d.probe==ai::SenseKind::Cover && d.queried==slot,"Wrong request");
    require(out.request_logits[ai::AutoPrimary]==16 && out.request_logits[ai::AutoJump]==-16,
        "Binary logit bounds must preserve signs");
    require(out.heads[0].real()>0 && out.heads[0].imag()<0 &&
            out.heads[1].real()>0 && out.heads[1].imag()<0,"Signed motion or look lost");
    require(out.memory[0]>0 && out.memory[1]<0 && std::abs(4*out.memory[0]+3*out.memory[1])<1e-6,
        "Complex state rotated during radial gate");
    require(out.memory.back()>0 && out.memory.back()<1 && out.clock_periods[1]==17,"First recurrent clock update");
    in.memory=out.memory;
    require(net::predict(*bank,in,d).memory.back()>out.memory.back(),"Clock continuity");
    in.memory[1]=std::numeric_limits<float>::quiet_NaN();
    rejects([&]{net::predict(*bank,in,d);},"Invalid recurrent input");
    in.memory={};in.model=0;
    rejects([&]{net::predict(*bank,in,d);},"Cross-role alias");
    in.model=role;
    auto &o=in.observation;
    o.objects[slot][ai::AutoVisible]=0;
    rejects([&]{net::predict(*bank,in,d);},"Hidden eligible focus");
    o.objects[slot][ai::AutoFocusEligible]=0;
    o.self[net::SearchReady]=0;
    bank->weights.plan.out.bias[0]=-1.e7f;
    bank->weights.probe.out.bias[0]=-1.e7f;
    net::predict(*bank,in,d);
    require(!d.plan && d.focus==ai::autonomous_none && d.sweep==net::Sweep::None && d.probe==ai::SenseKind::None,
        "Ineligible masked index selected over a very negative legal choice");
}
void evidence() {
    curved::Actor actor{};actor.handle={pilot};
    const curved::h3::Space space(128);
    actor.position=space.from_fermi(0,0);
    actor.yaw=.6;
    const auto last=space.offset(actor.position,-3.,0.,4.,actor.yaw);
    actor.awareness.push_back({{enemy},last,.74,12.,-1,curved::Awareness::Suspicious,9.});
    actor.awareness.push_back({{enemy+2},actor.position,1.,9.,8.,curved::Awareness::Alert,9.8});
    actor.awareness.push_back({{enemy+3},actor.position,.9,16.,9.9,curved::Awareness::Unaware,9.9});
    const std::array runes{
        curved::GroundRune{{actor.position},enemy,1,8.,18.,20.},
        curved::GroundRune{{last},pilot,0,10.5,17.,20.}};
    ai::AutonomousObservation o;
    const auto &s=o.self;
    actor.camouflage_until=11.75;
    curved::field_evidence(actor,o,space,10.,runes);
    require(s[net::CamouflageRemaining]==1.75f,"Own concealment timer missing");
    require(s[net::HasEvidence] && std::abs(s[net::EvidenceRight]+3)<.01 &&
        std::abs(s[net::EvidenceForward]-4)<.01 && s[net::EvidenceAge]==1 &&
        s[net::Suspicion]==.74f,"Expired or unobserved location entered the packet");
    require(s[net::HasRune] && !s[net::RuneArmed] && s[net::RuneForward]==s[net::EvidenceForward],
        "Another actor's rune or early arming leaked");
    actor.combat_contacts.resize(1);
    actor.combat_contacts.front().ref=enemy;
    actor.combat_contacts.front().confirmed_dead=true;
    curved::field_evidence(actor,o,space,11.,runes);
    require(!s[net::HasEvidence] && !s[net::EvidenceRight] && s[net::RuneArmed],
        "Confirmed dead contact retained or armed state not observed");
    actor.combat_contacts.clear();
    curved::field_evidence(actor,o,space,17.,runes);
    require(!s[net::CamouflageRemaining],"Expired concealment remained active");
    require(!s[net::HasEvidence] && !s[net::HasRune] && !s[net::RuneArmed] && !s[net::RuneForward],
        "Expired evidence or placement retained");
    ai::AutonomousInput in{};in.model=role;
    in.observation=sample().autonomous_observation;
    in.observation.objects[slot]={};in.observation.typed.objects[slot]={};
    curved::field_evidence(actor,in.observation,space,10.,runes);
    net::Decision decision;
    net::predict(*create(role),in,decision);
    require(!decision.plan && decision.focus==ai::autonomous_none && decision.queried==ai::autonomous_none &&
        decision.traveling[26] && decision.traveling[28]<0,"Evidence created an actual target or lost its bearing");
}
void survey() {
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    const auto friend_slot=slot+1;
    auto &r=o.objects[friend_slot];
    r=o.objects[slot];r[ai::AutoRelation]=1;
    auto &facts=o.typed.objects[friend_slot];
    facts=o.typed.objects[slot];facts.identity=enemy+1;
    auto bank=create(role);
    net::Decision d;
    auto choose=[&]{net::predict(*bank,in,d);};
    choose();
    require(d.focus==slot && d.queried==slot && d.probe==ai::SenseKind::Cover,
            "Zero inspection readout overrode the original subject");
    auto &s=bank->weights.survey;
    s.weights[0][0]=1;
    s.weights[0][6]=-2;
    s.weights[1][0]=5;
    choose();
    require(d.focus==slot && d.queried==friend_slot && d.probe==ai::SenseKind::Effects &&
            d.probe_eligible[unsigned(d.probe)] && d.survey_score==1,
            "Independent inquiry changed combat focus or requested cover on a friend");
    r[net::InspectedEffects]=.82f;
    choose();
    require(d.queried==slot && d.probe==ai::SenseKind::Cover && !d.survey_score,
            "A recent inspection did not suppress a redundant bid");
    r[net::InspectedEffects]=0;
    r[ai::AutoVisible]=0;
    rejects(choose,"Hidden ally should not keep an eligible pointer");
    r[ai::AutoFocusEligible]=0;
    choose();
    require(d.queried==slot,"Inspected a hidden ally");
    r[ai::AutoVisible]=r[ai::AutoFocusEligible]=1;
    o.self[net::ProbeReady]=0;
    choose();
    require(d.queried==ai::autonomous_none && d.probe==ai::SenseKind::None &&
            !d.survey_score,"A survey bypassed the request cooldown");
}
void information() {
    curved::Actor actor{};actor.handle={pilot};
    const curved::h3::Space space(128);
    actor.position=space.from_fermi(0,0);
    auto s=sample();
    auto &o=s.autonomous_observation.self;
    auto &x=s.input.observation;
    const auto ask=[&](unsigned tick,ai::SenseRequest query={}) {
        curved::field_feedback(actor,s,query,space,tick,double(tick)/30.);
    };
    actor.combat_search.pending=false;
    actor.combat_search.decision_tick=10;
    x[ai::SenseStatus]=1;
    x[ai::SenseNegativeEffects+ai::EffectIdHigh]=.8f;
    ask(20,{ai::SenseKind::Effects,enemy});
    auto &contact=s.autonomous_observation.objects[slot];
    require(contact[net::InspectedEffects]==1 && !contact[net::InspectedCover],
        "Effect and cover inspection recency conflated");
    require(o[net::ReplySlot]==slot+1 && o[net::Negative] && !o[net::Positive] &&
            !o[net::ProbeReady] && !o[net::SearchReady],"Invalid subject or request cooldown");
    s.autonomous_ids[slot]=enemy+42;
    ask(23);
    require(!contact[net::InspectedEffects],"New slot occupant inherited last inspection");
    {
        auto copy=sample();
        auto owner=actor;
        auto &packet=copy.autonomous_observation;
        std::swap(copy.autonomous_ids[slot],copy.autonomous_ids[slot+1]);
        std::swap(packet.typed.objects[slot],packet.typed.objects[slot+1]);
        std::swap(packet.objects[slot],packet.objects[slot+1]);
        curved::field_feedback(owner,copy,{},space,56,56./30.);
        require(packet.objects[slot+1][net::InspectedEffects]==.5f && !packet.objects[slot][net::InspectedEffects] &&
                !packet.self[net::Negative],"Prior inspection lost its identity or supplied a stale effect");
        curved::field_feedback(owner,copy,{},space,92,92./30.);
        require(!packet.objects[slot+1][net::InspectedEffects] && owner.combat_search.inspections.empty(),
                "Expired inspection kept suppressing measurements");
    }
    require(!o[net::ReplySlot] && !o[net::ReplyStatus] && !o[net::Negative],
            "A replacement contact inherited a probe result");
    const auto delayed=sample();
    auto stale_case=[&](const auto &invalidate) {
        auto copy=delayed;
        copy.input.observation=x;
        invalidate(copy);
        auto owner=actor;
        curved::field_feedback(owner,copy,{ai::SenseKind::Effects,enemy},space,24,.8);
        const auto &reply=copy.autonomous_observation.self;
        require(reply[net::ReplyStatus]<0 && !reply[net::ReplySlot] && !reply[net::Negative],
                "An invalid delayed subject was reported ready");
    };
    stale_case([](auto &v){v.autonomous_ids[slot]=enemy+42;});
    stale_case([](auto &v){v.autonomous_ids[slot+1]=enemy;});
    stale_case([](auto &v){v.autonomous_observation.typed.objects[slot].identity=enemy+1;});
    stale_case([](auto &v){v.autonomous_observation.objects[slot][ai::AutoVisible]=0;});
    ask(32);
    require(o[net::ProbeReady] && !o[net::SearchReady],"Probe and sweep cooldowns were coupled");
    x[ai::CanProbeRoute]=x[ai::CanProbeView]=x[ai::CanProbeTerrain]=1;
    auto &ahead=s.terrain_points[unsigned(ai::TerrainTarget::Ahead)];
    auto &goal=s.terrain_points[unsigned(ai::TerrainTarget::Objective)];
    ahead=space.from_fermi(0,4);goal=space.from_fermi(3,12);
    s.terrain_view=space.from_fermi(2,9);
    ask(40);
    require(o[net::SearchReady] && o[net::CanFloor] && o[net::CanView] && o[net::CanRoute],
            "A complete terrain request was masked");
    auto &reply=actor.combat_terrain.emplace();
    reply.tick=43;reply.status=ai::TerrainReply::Ready;
    reply.request={ai::SenseKind::Route,0,ai::TerrainTarget::Objective,*goal,{},s.terrain_revision};
    reply.length=16;reply.direct=false;
    x[ai::TerrainResultKind]=2;
    ask(43,reply.request);
    require(o[net::RouteLength]==16 && o[net::Detour] && !o[net::NoRoute],"Route advice lost");
    reply.direct.reset();
    ask(43,reply.request);
    require(!o[net::Detour],"Unknown straight-line status invented an obstacle");
    reply.path[ai::path_samples]=space.from_fermi(7.,6.);
    ask(43,reply.request);
    require(o[net::Detour],"Known route corner lost when the direct sweep was skipped");
    goal=space.from_fermi(3,-12);
    const auto stale=[&]{return o[net::TerrainStatus]==float(ai::TerrainReply::Stale);};
    ask(46);
    require(stale() && !o[net::RouteLength] && !o[net::Detour],"Previous route described a replacement goal");
    reply.tick=55;reply.visible=true;
    reply.request={ai::SenseKind::View,0,ai::TerrainTarget::Ahead,*ahead,*s.terrain_view,s.terrain_revision};
    x[ai::TerrainResultKind]=3;
    ask(55,reply.request);
    require(o[net::Exposed],"Missing exposure reading");
    s.terrain_view=space.from_fermi(-10,12);
    ask(58);
    require(stale() && !o[net::Exposed],"Exposure was shared with a different viewer");
    reply.tick=67;reply.status=ai::TerrainReply::NoSupport;
    reply.request={ai::SenseKind::Floor,0,ai::TerrainTarget::Ahead,*ahead,{},s.terrain_revision};
    x[ai::TerrainResultKind]=1;
    ask(67,reply.request);
    require(o[net::NoFloor],"Negative floor result lost");
    ahead=space.from_fermi(0,-4);
    ask(70);
    require(stale() && !o[net::NoFloor],"A turn left the previous ledge ahead of the pilot");
    ahead=reply.request.point;
    ++s.terrain_revision;
    ask(73);
    require(stale() && !o[net::NoFloor],"Old geometry retained a missing floor");
    ask(85);
    require(!o[net::TerrainKind] && !o[net::TerrainStatus],"Expired response reappeared");
}
void support(const std::filesystem::path &root) {
    constexpr unsigned ally=slot+2;
    constexpr std::uint64_t patient=enemy+1;
    auto banks=roster();auto bank=create(role);
    auto &score=bank->weights.skill;
    score.l1.weights[0][2]=3;score.l2.weights[0][0]=2;score.out.weights[1][0]=2;
    score.out.bias[0]=21; // A still higher, masked action must have no effect.
    bank->digest=net::parameter_digest(bank->weights);
    banks[role]=bank;
    auto s=sample();auto &o=s.autonomous_observation;
    s.autonomous_ids[ally]=patient;s.sense_contacts[1]=patient;
    o.objects[ally]=o.objects[slot];o.objects[ally][ai::AutoRelation]=1;
    o.typed.objects[ally]=o.typed.objects[slot];o.typed.objects[ally].identity=patient;
    ai::AutonomousInput in{};in.model=role;in.observation=o;
    net::Decision d;
    auto out=net::predict(*bank,in,d);
    require(d.skill==net::ordinary && d.focus==slot && out.request_logits[ai::AutoPrimary]>0,"Illegal skill overrode normal firing");
    o.trigger_mask|=1u<<ai::AutoLeftBumper;
    in.observation=o;
    out=net::predict(*bank,in,d);
    require(d.skill==1 && d.focus==ally && d.queried==slot && out.request_logits[ai::AutoPrimary]<0 &&
        out.request_logits[ai::AutoLeftBumper]>0 && out.request_logits[ai::AutoRightBumper]<0,
        "Support selection conflicted with an attack or reassigned its query");
    in.observation.objects[ally][ai::AutoVisible]=in.observation.objects[ally][ai::AutoFocusEligible]=0;
    net::predict(*bank,in,d);
    require(d.skill==net::ordinary && d.focus==slot,"Invisible ally stole an action");
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},
        std::make_unique<net::Frozen>(banks),net::frozen_options());
    learner.mode(ai::Mode::Frozen);
    learner.tick(3,std::span(&s,1));
    const auto *choice=learner.last_choice(pilot);
    require(choice && choice->autonomous && choice->autonomous->focus_id==patient &&
        choice->autonomous->pressed(ai::AutoLeftBumper) && !choice->autonomous->pressed(ai::AutoPrimary) &&
        learner.take_sense_request(pilot).target==enemy,"Skill target and queried identity merged during publication");
}
void preparation() {
    auto bank=create(role);
    auto &bias=bank->weights.skill.out.bias;
    bias[8]=7;bias[9]=6;bias[10]=5;
    bias[11]=-.2f;bias[12]=.7f;bias[13]=.9f;bias[14]=-1.25f;
    ai::AutonomousInput input{};input.model=role;input.observation=sample().autonomous_observation;
    auto &o=input.observation;
    net::Decision d;
    auto out=net::predict(*bank,input,d);
    require(d.skill==10 && d.focus==slot && out.request_logits[ai::AutoPrimary]>0,
        "Unavailable movement or secondary was selected");
    o.self[ai::AutoBaseWalkSpeed]=.7f;
    out=net::predict(*bank,input,d);
    require(d.skill==9 && d.focus==slot && out.heads[0].real()==-.2f && out.heads[0].imag()==.7f &&
        out.heads[1].real()==.9f && out.heads[1].imag()==-1.25f &&
        std::ranges::none_of(out.request_logits,[](float v){return v>0;}),
        "A reposition leaked a request, lost its target or used the wrong axis");
    o.trigger_mask|=1u<<ai::AutoSecondary;
    out=net::predict(*bank,input,d);
    require(d.skill==9,"A masked secondary bypassed the typed action mask");
    o.weapon_mask|=1u<<unsigned(ai::Intent::Secondary);
    out=net::predict(*bank,input,d);
    require(d.skill==8 && out.request_logits[ai::AutoSecondary]>0 && out.request_logits[ai::AutoPrimary]<0,
        "Secondary competed with a primary attack");
    bias[7]=12;bias[4]=10;o.trigger_mask|=1u<<ai::AutoRelease;
    out=net::predict(*bank,input,d);
    require(d.skill==8,"An unrelated weapon release was interpreted as a held rune");
    o.self[ai::AutoAbilityBegin+36]=.6f;
    out=net::predict(*bank,input,d);
    require(d.skill==7 && out.request_logits[ai::AutoRelease]<0,"Early rune release");
    bias[7]=0;
    out=net::predict(*bank,input,d);
    require(d.skill==4 && out.request_logits[ai::AutoRelease]>0,"A held rune could not release");
}
void targeting() {
    using curved::WeaponPhase;
    auto bank=create(role);
    ai::AutonomousInput input{};input.model=role;input.observation=sample().autonomous_observation;
    auto &o=input.observation;
    auto &r=o.objects[slot];
    r[ai::AutoDrawing]=.22f;
    r[ai::AutoStateBegin+2]=float(WeaponPhase::Recover);
    o.typed.objects[slot].capabilities=unsigned(curved::Capability::Move);
    net::Decision d;
    net::predict(*bank,input,d);
    require(!d.planning[26] && !d.planning[27] && !d.fighting[16] && !d.fighting[42] &&
        !d.pressure[52] && !d.pressure[53] && d.focus==slot,
        "Nonzero default reach or recovery was interpreted as an attack");
    o.typed.objects[slot].capabilities|=unsigned(curved::Capability::Projectile);
    r[ai::AutoStateBegin+2]=float(WeaponPhase::Draw);
    net::predict(*bank,input,d);
    require(d.planning[26]==.5f && d.planning[27] && d.fighting[16] && d.fighting[42]==.5f &&
        d.pressure[52] && d.pressure[53],"Bow preparation was lost");
    r[ai::AutoStateBegin+2]=float(WeaponPhase::Blade);
    require(!net::preparing_attack(r),"Blade follow-through became a second attack");
    r[ai::AutoWindupLeft]=.06f;
    require(net::preparing_attack(r),"Blade windup was ignored");
}
void tactics() {
    auto bank=create(role);
    ai::AutonomousInput input{};input.model=role;input.observation=sample().autonomous_observation;
    auto &o=input.observation;
    constexpr unsigned ally=slot+1;
    o.objects[ally]=o.objects[slot];o.typed.objects[ally]=o.typed.objects[slot];
    o.typed.objects[ally].identity=enemy+1;
    auto &a=o.objects[ally];
    a[ai::AutoRelation]=1;a[ai::AutoForward]=a[ai::AutoDistance]=8;
    bank->weights.coordination.weights[0][2]=5;
    bank->weights.maneuver.weights[3][20]=2;
    net::Decision d;
    auto y=net::predict(*bank,input,d);
    require(std::abs(d.coordination[2]-.5f)<1.e-6f && std::abs(y.focus_logits[slot]-6.5f)<1.e-6f && d.focus==slot,
            "Teammate facing an opponent was lost");
    require(d.maneuver[20] && !d.maneuver[21] && y.heads[1].imag()>1.f,
            "Group movement projection was not applied");
    a[ai::AutoFacingYaw]=3.14f;
    y=net::predict(*bank,input,d);
    require(!d.coordination[2] && y.focus_logits[slot]==4,"A teammate looking away seemed to focus fire");
    a[ai::AutoVisible]=a[ai::AutoFocusEligible]=0;a[ai::AutoFacingYaw]=0;
    y=net::predict(*bank,input,d);
    require(!d.coordination[2] && !d.coordination[0] && !d.maneuver[20] && d.maneuver[21] && y.heads[1].imag()<0,
            "An unseen teammate changed coordination");
    bank->weights.utility.weights[0][12]=6;
    y=net::predict(*bank,input,d);
    require(d.skill==net::ordinary,"Tactical utility bypassed action availability");
    o.trigger_mask|=1u<<ai::AutoRightBumper;
    y=net::predict(*bank,input,d);
    require(d.skill==0 && d.focus==slot && y.request_logits[ai::AutoRightBumper]==6.f,
            "Tactical utility failed to select its observed subject");
    net::Vec<36> p{};
    p[6]=p[8]=p[23]=1;p[13]=.25f;
    auto site=net::team::tactics(p);
    require(site[8] && !site[1],"Solo defense confused with group contest");
    p[14]=.75f;p[23]=0;
    site=net::team::tactics(p);
    require(!site[8] && site[1] && site[24] && !site[25],"Large formation confused with small group");
}
void planning_context() {
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    const auto i=ai::autonomous_actor_rows;
    auto &g=o.objects[i];
    auto &facts=o.typed.objects[i];
    facts.identity=enemy+1;facts.valid=facts.direction_known=facts.state_known=1;
    g[ai::AutoPresent]=g[ai::AutoGoalEligible]=1;
    g[ai::AutoForward]=g[ai::AutoDistance]=1;
    g[ai::typed_scene_state+2]=1;
    g[ai::typed_scene_state+6]=.6f;
    net::Decision d;
    const auto &p=d.planning;
    for(float relation:{1.f,-1.f,0.f}) {
        g[ai::AutoRelation]=relation;
        g[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Exit)]=1;
        g[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Site)]=0;
        net::predict(*bank,in,d);
        require(p[5] && p[7] && !p[6] && !p[8] && !p[23] && !p[24] && !p[25],
                "An exit leaked allegiance or progress into the control-site inputs");
        facts.current_goal=1;
        facts.current_focus=0;
        o.typed.self.requested=o.typed.self.accepted=1u<<ai::AutoUse;
        net::predict(*bank,in,d);
        require(p[10],"A receipt on a different object completed a new trip");
        facts.current_focus=1;
        o.typed.self.accepted=0;
        net::predict(*bank,in,d);
        require(p[10],"Rejected Use prematurely ended the trip");
        o.typed.self.accepted=1u<<ai::AutoUse;
        net::predict(*bank,in,d);
        require(!p[10],"A completed trip remained pending on an acknowledged destination");
        g[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Exit)]=0;
        g[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Site)]=1;
        net::predict(*bank,in,d);
        require(p[10] && p[6] && !p[7] && p[8] && bool(p[23])==(relation>0) && bool(p[24])==(relation<0) &&
                p[25]==.6f,"Site status, owner or progress lost in the planner");
    }
}
void flag_goals() {
    auto bank=create(role);
    // The shared sample contains a visible enemy. Give the fixture a
    // travel plan so the native release-on-engage rule keeps the goal.
    bank->weights.plan.out.bias[2]=9;
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    const auto i=ai::autonomous_actor_rows;
    for(unsigned j:{i,i+1}) {
        auto &a=o.objects[j];auto &facts=o.typed.objects[j];
        facts.identity=enemy+j;facts.valid=facts.direction_known=facts.state_known=1;
        a[ai::AutoPresent]=a[ai::AutoGoalEligible]=1;
        a[ai::AutoForward]=a[ai::AutoDistance]=7;
        a[ai::AutoRelation]=j==i?-1.f:1.f;
        a[ai::typed_scene_state+1]=1;
        a[ai::AutoStateBegin+unsigned(j==i?curved::AutonomousKind::Flag:curved::AutonomousKind::Stand)]=1;
    }
    auto &head=bank->weights.relay;
    net::Decision d;
    const auto before=net::predict(*bank,in,d);
    require(d.plan==2 && !d.relay_bids[0] && before.goal_logits[i]==2 &&
            before.goal_logits[i]==before.goal_logits[i+1],"Zero flag projection changed a choice");
    head.weights[0][18]=1;
    head.weights[0][23]=2;
    head.weights[1][23]=1;
    head.weights[2][10]=-1;
    const auto outbound=net::predict(*bank,in,d);
    require(outbound.goal_logits[i]>outbound.goal_logits[i+1],"Available opposing flag was not addressable");
    o.self[ai::AutoContextBegin+5]=1;
    o.objects[i][ai::typed_scene_state+3]=1;
    const auto carrying=net::predict(*bank,in,d);
    require(d.plan==2 && d.goal==i+1 && d.relay[23] && d.modes[2]==21 && d.relay_bids[2]==-30 &&
            carrying.request_logits[ai::AutoMount]<-20,"Carrying lost the home stand or the mount correction");
    auto &a=o.objects[i];
    a[ai::typed_scene_state+4]=1;
    o.typed.objects[i].state_known=0;
    const auto unknown=net::relay_features(o,i,1,0,0);
    require(!unknown[7] && !unknown[8] && !unknown[9] && !unknown[18],"Private flag state leaked through fog");
    o.self[ai::AutoContextBegin+5]=0;
    auto &b=o.objects[i+1];
    b[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Stand)]=0;
    b[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Site)]=1;
    head.bias[0]=1;
    require(net::relay_scores(bank->weights,net::relay_features(o,i+1,1,0,0))[0]==0,
            "An ordinary post activated flag-specific coefficients");
}
void escorts() {
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    net::Decision d;
    auto &w=bank->weights.escort;
    w.weights[0][8]=10;
    w.weights[1][21]=6;
    w.weights[2][8]=12;
    const auto plain=net::predict(*bank,in,d);
    require(plain.focus_logits[slot]==4 && !d.escort[0],"No-flag fight acquired a carrier");
    const unsigned i=ai::autonomous_actor_rows;
    auto &a=o.objects[i];auto &f=o.typed.objects[i];
    f.identity=enemy+i;f.parent=enemy;f.valid=f.direction_known=f.state_known=1;
    a[ai::AutoPresent]=a[ai::AutoVisible]=a[ai::AutoGoalEligible]=1;
    a[ai::AutoForward]=a[ai::AutoDistance]=12;
    a[ai::AutoRelation]=1;
    a[ai::typed_scene_state+3]=1;
    a[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Flag)]=1;
    const auto challenge=net::predict(*bank,in,d);
    require(d.escort[8] && d.escort[6] && d.escort[25] && d.plan==2 && d.goal==i &&
            challenge.focus_logits[slot]==14 && challenge.goal_logits[i]==8 && d.modes[2]==13,
            "Visible carrier did not reach all three learned decisions");
    o.typed.objects[slot].identity=f.parent=enemy+29;
    require(net::predict(*bank,in,d).focus_logits==challenge.focus_logits,"Numeric keys changed a carrier bid");
    const auto hidden=[&] {
        const net::Escort ctx(o,1,.25f,0);
        require(!ctx.actor(o,slot)[8] && !ctx.base[6],"An unconfirmed link exposed a carrier");
    };
    f.parent=enemy;hidden();f.parent=enemy+29;
    a[ai::AutoVisible]=0;hidden();a[ai::AutoVisible]=1;
    f.state_known=0;hidden();f.state_known=1;
    a[ai::AutoAge]=.1f;hidden();a[ai::AutoAge]=0;
    a[ai::AutoRelation]=-1;hidden();
    o.objects[slot][ai::AutoVisible]=0;a[ai::AutoRelation]=1;hidden();
    o.objects[slot][ai::AutoVisible]=1;
    a[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Flag)]=0;
    a[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Carrier)]=1;
    a[ai::AutoRelation]=-1;
    f.identity=curved::autonomous_object_id(curved::AutonomousKind::Carrier,enemy+29);
    const net::Escort gulch(o,1,.25f,0);
    require(gulch.actor(o,slot)[8],"Typed carrier row did not link to the corresponding visible body");
    o.objects[slot][ai::AutoRelation]=a[ai::AutoRelation]=1;
    const auto j=(slot+1)%ai::autonomous_actor_rows;
    o.objects[j]=o.objects[slot];o.objects[j][ai::AutoRelation]=-1;
    o.typed.objects[j]=o.typed.objects[slot];o.typed.objects[j].identity=enemy;
    const net::Escort guard(o,1,.25f,.25f);
    require(guard.actor(o,slot)[9] && guard.actor(o,j)[10]==1 &&
            !guard.actor(o,j)[8],"Missed a visible threat next to a friendly runner");
    o.objects[slot][ai::AutoVisible]=0;
    require(!net::Escort(o,1,.25f,0).actor(o,j)[10],"Hidden teammate leaked a threat location");
}
void exchanges() {
    namespace team=net::team;
    using curved::Capability;
    using curved::WeaponStyle;
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    auto &target=o.objects[slot];auto &facts=o.typed.objects[slot];
    auto &w=bank->weights.exchange;
    net::Decision d;
    const auto original=net::predict(*bank,in,d);
    target[ai::AutoWeaponKind]=float(WeaponStyle::Bow);
    const auto zero=net::predict(*bank,in,d);
    require(original.heads==zero.heads && d.equipment[1] && d.exchange[0] && d.exchange[3],
            "A zero extension perturbed an isolated encounter");
    for(unsigned j=0;j<6;++j)w.weights[2][j*32]=float(j+2);
    auto movement=[&] {return net::predict(*bank,in,d).heads[1].real()-zero.heads[1].real();};
    require(movement()==3,"Bow equipment did not select its movement weights");
    facts.capabilities|=unsigned(Capability::Shield);
    require(movement()==2.5f,"Hybrid observations did not normalize their combined response");
    target[ai::AutoWeaponKind]=float(WeaponStyle::Blade);
    for(auto [key,index]:{std::pair{Capability::Shield,0u},{Capability::Heal,2u},{Capability::Rune,3u},
                          {Capability::Judgment,4u},{Capability::Sneak,5u}}) {
        facts.capabilities=unsigned(Capability::Melee)|unsigned(key);
        require(movement()==float(index+2),"Incorrect capability column");
    }
    const auto fixed=net::predict(*bank,in,d);
    facts.identity=enemy+82;
    target[ai::AutoClassId]=6;
    require(net::predict(*bank,in,d).heads==fixed.heads,"An identity or class number drove a response");
    auto &other=o.objects[slot+1];other=target;
    o.typed.objects[slot+1]=facts;o.typed.objects[slot+1].identity=enemy+81;
    require(movement()==0 && !d.equipment[5],"Used an isolated response in a visible group");
    other[ai::AutoVisible]=other[ai::AutoFocusEligible]=0;
    require(movement()==7 && d.equipment[5],"A hidden bystander leaked into the exchange");
    facts.capabilities=0;
    target[ai::AutoWeaponKind]=float(WeaponStyle::Bow);
    net::predict(*bank,in,d);
    require(!d.equipment[1] && !d.exchange[0],"Unarmed target acquired a threatening weapon");
}
void formation() {
    namespace team=net::team;
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    auto &o=in.observation;
    o=sample().autonomous_observation;
    auto &ally=o.objects[slot+1];ally=o.objects[slot];
    auto &who=o.typed.objects[slot+1];who=o.typed.objects[slot];who.identity=enemy+1;
    who.capabilities=unsigned(curved::Capability::Melee);
    ally[ai::AutoRelation]=1;ally[ai::AutoReach]=2;ally[ai::AutoDistance]=4;
    ally[ai::AutoForward]=0;ally[ai::AutoRight]=4;
    const unsigned goal=ai::autonomous_actor_rows;
    auto &site=o.objects[goal];auto &facts=o.typed.objects[goal];
    facts.valid=facts.state_known=facts.direction_known=1;facts.identity=enemy+2;
    site[ai::AutoPresent]=site[ai::AutoGoalEligible]=1;
    site[ai::AutoDistance]=site[ai::AutoForward]=10;
    site[ai::AutoStateBegin+unsigned(curved::AutonomousKind::Site)]=1;
    auto &w=bank->weights;
    net::Decision d;
    auto first=net::predict(*bank,in,d);
    require(d.plan==1 && first.memory[team::Engaged] && first.memory[team::Duration]==.1f &&
            first.memory[team::Pressure]==.25f && !d.commitment[1],"Plan feedback used future data");
    in.memory=first.memory;
    w.formation.weights[1][5]=2;
    w.opportunity.weights[0][13]=3;
    w.posture.weights[5][5]=10;
    auto right=net::predict(*bank,in,d);
    require(d.formation[5]==1 && right.heads[1].imag()>1 && right.focus_logits[slot]==7 &&
            right.request_logits[ai::AutoSprint]==10,"A right-hand ally missed the formation projections");
    require(d.commitment[1] && !d.commitment[2] && right.memory[team::Duration]==.2f,
            "Did not retain engagement across decision ticks");
    ally[ai::AutoRight]=-4;
    auto left=net::predict(*bank,in,d);
    require(d.formation[5]==-1 && left.heads[1].imag()<-1,"Formation readout lost its lateral sign");
    w.commitment.weights[0][1]=9;
    const auto travel=net::predict(*bank,in,d);
    require(d.plan==2 && travel.memory[team::Traveling] && !travel.memory[team::Engaged] &&
            travel.memory[team::Duration]==.1f,"A changed plan retained the old duration");
    in.memory={};
    ally[ai::AutoVisible]=ally[ai::AutoFocusEligible]=0;
    const auto solo=net::predict(*bank,in,d);
    require(d.plan==1 && !d.formation[5] && !d.posture[0] && !d.commitment[0] && solo.focus_logits[slot]==4,
            "Hidden support affected a solo fight");
    auto &foe=o.objects[slot];
    foe[ai::AutoVisible]=foe[ai::AutoFocusEligible]=0;
    foe[ai::AutoAge]=.25f;
    auto remembered=team::formation(o);
    require(remembered.recent==.75f && !remembered.contacts && !remembered.active() &&
            !remembered.threat.forward && !remembered.threat.right,"A last-seen row disclosed a live threat");
    foe[ai::AutoAge]=2;
    require(!team::formation(o).recent,"Stale contacts contributed to fresh pressure");
}
void movement() {
    {
        auto bank=create(3);
        auto &readout=bank->weights.release;
        readout.weights[0][0]=2;
        readout.weights[1][16]=-.4f;
        ai::AutonomousObservation o{};
        net::Decision d{};
        d.plan=1;d.focus=0;d.tracking[1]=.25f;d.stabilize[0]=.5f;
        o.trigger_mask=0;
        o.objects[0][ai::AutoVisible]=1;
        o.self[ai::AutoAbilityBegin+25]=float(curved::WeaponPhase::Draw);
        ai::AutonomousOutput out{};
        out.request_logits[ai::AutoRelease]=1;
        out.heads[1]={1,2};
        net::release_aim(bank->weights,o,out,d);
        require(!d.release_window,"Ineligible release moved the look stick");
        o.trigger_mask=1u<<ai::AutoRelease;
        out.request_logits[ai::AutoRelease]=-1;
        net::release_aim(bank->weights,o,out,d);
        require(!d.release_window,"Holding the bow activated the release readout");
        out.request_logits[ai::AutoRelease]=1;
        net::release_aim(bank->weights,o,out,d);
        require(d.release_window && out.heads[0].real()==.5f && out.heads[0].imag()==-.2f &&
                out.heads[1]==std::complex<float>(1,2) && out.request_logits[ai::AutoRelease]==1,
                "Release readout touched a different control");
        d.release_window=false;
        o.self[ai::AutoAbilityBegin+25]=float(curved::WeaponPhase::Charge);
        o.self[net::quick_cast]=1;o.self[net::quick_remaining]=.15f;
        net::release_aim(bank->weights,o,out,d);
        require(!d.release_window,"Quick cast applied correction before its last tick");
        out.request_logits[ai::AutoRelease]=-1;
        o.self[net::quick_remaining]=float(curved::limits::step);
        o.objects[0][ai::AutoVisible]=0;
        net::release_aim(bank->weights,o,out,d);
        require(!d.release_window,"An unseen target activated the release readout");
        o.objects[0][ai::AutoVisible]=1;
        net::release_aim(bank->weights,o,out,d);
        require(d.release_window && out.heads[0].real()==1,"Quick cast missed the automatic release tick");
    }
    {
        ai::AutonomousObservation o{};
        net::Decision d{};
        d.tracking[2]=1;
        d.trajectory[8]=-.32f;
        o.self[ai::AutoEffectiveSideSpeed]=.6f;
        o.self[ai::AutoLastMoveRight]=-.8f;
        o.self[ai::AutoMeasuredRight]=-.25f;
        const auto stop=net::team::stabilization(o,d,{0,.1f});
        const auto swap=net::team::stabilization(o,d,{0,1.3f});
        require(!stop[0] && !stop[8] && swap[0]>.4f && swap[8]==swap[0] &&
                swap[9]==d.trajectory[8] && swap[11]<0 && swap[2]==-.25f,
                "New stick, physical velocity and previous move lost their separate signs");
        o.self[ai::AutoEffectiveSideSpeed]=0;
        require(!net::team::stabilization(o,d,{0,1.3f})[0],
                "Stationary support incorrectly predicted a full sidestep");
        o.self[ai::AutoBaseWalkSpeed]=.65f;
        d.tracking[2]=0;d.tracking[1]=1;
        require(net::team::stabilization(o,d,{1.3f,0})[0]<-.4f,
                "Follow-through used camera axes instead of target bearing");
    }
    const curved::h3::Space space(128);
    curved::ObservedMotion track{};
    curved::CombatContactMemory contact{};
    contact.ref=enemy;
    const auto eye=space.from_fermi(-1,2);
    contact.point=space.from_fermi(4,20);
    contact.velocity=space.frame(contact.point).east*4.;
    net::team::Row seen{};
    auto sample_motion=[&](unsigned tick,double yaw=0.) {
        contact.last_seen=tick;
        seen.fill(0);
        curved::observe_field_motion(track,contact,seen,space,eye,space.frame(eye,yaw));
        contact.previous_seen=tick;
        contact.previous_point=contact.point;
    };
    sample_motion(3);
    require(!seen[net::Tracked] && !seen[net::Variability],"First contact invented a velocity history");
    contact.point=space.exp(contact.previous_point,contact.velocity*.1);
    contact.velocity=space.transport(contact.previous_point,contact.point,contact.velocity);
    sample_motion(6,1.3);
    require(seen[net::Tracked]>.09f && seen[net::Variability]<1.e-5f && seen[net::MeanSpeed]>3.99f,
            "A camera turn or transport looked like target acceleration");
    contact.velocity=contact.velocity*(-1.);
    sample_motion(9);
    require(seen[net::Variability]>.60f && !seen[net::SinceTurn] && seen[net::MeanRight]>0,
            "Direction reversal lost its previous bearing");
    sample_motion(12);
    require(seen[net::SinceTurn]>.09f && seen[net::Variability]<.62f,"Reversal history failed to decay");
    sample_motion(24);
    require(!seen[net::Tracked] && !seen[net::Variability],"Hidden motion was assumed continuous");
    sample_motion(27);
    ++contact.ref;
    sample_motion(30);
    require(!seen[net::Tracked],"Actor replacement inherited old motion");
    auto bank=create(role);
    ai::AutonomousInput in{};in.model=role;
    in.observation=sample().autonomous_observation;
    auto &o=in.observation;
    auto &target=o.objects[slot];
    target[ai::AutoDistance]=target[ai::AutoForward]=28;
    target[ai::AutoObjectVelocityForward]=3;
    target[ai::AutoObjectVelocityRight]=4;
    o.self[ai::AutoVelocityRight]=-2;
    o.self[ai::AutoMaxStamina]=o.self[ai::AutoStamina]=12;
    o.typed.objects[slot].velocity_known=1;
    bank->weights.trajectory.weights[0][0]=1;
    bank->weights.trajectory.weights[0][8]=-1;
    bank->weights.pursuit.weights[4+ai::AutoSprint][2]=5;
    net::Decision d;
    auto y=net::predict(*bank,in,d);
    require(d.pursuit[2] && y.request_logits[ai::AutoSprint]==5 && d.trajectory[0]==.5f &&
        d.trajectory[8]==-.25f && std::abs(y.heads[0].real()-1.35f)<1.e-5f,
        "Departing target, shooter carry or measured lead sign lost");
    target[net::Tracked]=1;
    target[net::Variability]=1;
    bank->weights.adaptation.weights[0][0]=-.5f;
    y=net::predict(*bank,in,d);
    require(d.adaptation[0]==.5f && std::abs(y.heads[0].real()-1.1f)<1.e-5f,
            "Visible movement history did not affect learned lead");
    o.typed.objects[slot].velocity_known=0;
    y=net::predict(*bank,in,d);
    require(!d.pursuit[2] && !y.request_logits[ai::AutoSprint] && !d.trajectory[0] &&
            std::abs(y.heads[0].real()-.85f)<1.e-5f,"Unknown velocity leaked into aim or pursuit");
    d={};d.traveling[0]=d.traveling[5]=1;
    d.planning[6]=1;d.planning[14]=.5f;
    o.trigger_mask|=1U<<ai::AutoFollowRoute;
    const auto held=net::team::navigation(o,d);
    require(held[2] && held[8] && !held[0],"Retained route confused with the next desired route");
    o.self[net::GoalReady]=1;
    const auto change=net::team::navigation(o,d);
    require(!change[2] && !change[8] && change[4],"An active goal choice looked locked");
    o.trigger_mask&=~(1U<<ai::AutoFollowRoute);
    require(net::team::navigation(o,d)[0],"Lost local controls without a route");
    o.self[ai::AutoContextBegin+3]=.75f;
    o.self[ai::AutoContextBegin+4]=7;
    const auto late=net::team::strategy(o,d.planning);
    require(late[0] && !late[1] && late[3],"A trailing team lost its public score or clock");
}
void preparation_gate(const std::filesystem::path &root) {
    using namespace curved;
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    MapRecipe recipe;
    recipe.id="field:gate";recipe.name="Gate";recipe.radius=48;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
    recipe.layout->grass_blades=false;
    recipe.layout->parallel_terrain_sight=true;
    recipe.layout->landscape_content=catalog.landscape_content;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-27.});
    Terrain terrain(recipe,917901,128,49);
    const auto &space=terrain.space();
    // A simulation can run on a short-lived match thread. A worker pool
    // joined in that thread's TLS destructor can hang Windows shutdown.
    require(bool(terrain.recipe().layout->landscape_content),"Sight fixture has no terrain pack");
    std::array<TerrainRay,12> rays{};
    for(unsigned i=0;i<rays.size();++i)
        rays[i]={space.from_fermi(0.,-12.,4.),space.from_fermi(double(i)-6.,12.,i%2?3.:1.)};
    std::jthread simulation([&] {
        TerrainSightBatch batch;
        batch.run(terrain,rays,12345678,1);
    });
    simulation.join();
    for(const auto &ray:rays)
        require(ray.clear==terrain.line_of_sight(ray.from,ray.to),"Parallel terrain visibility changed the ray");
    const auto at=[&](double z){return terrain.surface(space.from_fermi(0.,z));};
    Actor probe;
    probe.position=at(0);
    auto packet=sample();
    packet.input.observation[ai::CanProbeTerrain]=packet.input.observation[ai::CanProbeRoute]=1;
    packet.terrain_points[unsigned(ai::TerrainTarget::Ahead)]=at(4);
    for(double distance:{119.,121.}) {
        auto &goal=packet.terrain_points[unsigned(ai::TerrainTarget::Objective)];
        goal=at(distance);
        field_feedback(probe,packet,{},space,1,0.);
        require(bool(packet.autonomous_observation.self[net::CanRoute])==(distance<120.) &&
                probe_in_range(space,probe.position,*goal,true)==(distance<120.),"Mismatched physical query range");
    }
    require(probe_in_range(space,at(0),at(23),false) && !probe_in_range(space,at(0),at(25),false),
            "Local queries inherited the long route probe range");
    auto bank=create(role);
    auto &w=bank->weights;
    w.departure.bias={1,1,0,0,1,0,-1,-1};
    w.travel.out.bias[4+ai::AutoUse]=3;
    w.travel.out.bias[4+ai::AutoPrimary]=4;
    bank->digest=net::parameter_digest(w);
    auto banks=roster();banks[role]=bank;
    bool staging=false;
    unsigned decisions=0,misbound=0,illegal=0;
    auto gate_input=std::make_unique<ai::AutonomousInput>();
    const auto observe=[&](const ai::AutonomousInput &in,const ai::AutonomousOutput &,const net::Decision &d){
        ++decisions;
        *gate_input=in;
        const auto &o=in.observation;
        if (d.goal>=ai::autonomous_objects || o.self[net::GateSlot]!=float(d.goal+1) ||
            o.self[net::GateOpen]!=0 || o.self[net::GateForward]<.99f ||
            o.typed.objects[d.goal].identity!=autonomous_object_id(AutonomousKind::Gate,2) ||
            d.plan!=2) ++misbound;
        if (!staging || o.self[ai::AutoMountAvailable] || o.weapon_mask!=1 ||
            (o.trigger_mask&~((1U<<ai::AutoSprint)|(1U<<ai::AutoFollowRoute)))) ++illegal;
    };
    ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks),observe),net::frozen_options());
    learner.mode(ai::Mode::Frozen);
    World world(catalog,terrain,false,12,{},false);
    world.reinforce_rate=0;world.ai=true;world.combat=false;
    world.set_fast_forward(true);world.attach_combat_ai(&learner);
    unsigned uses=0;
    world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &list){
        for (int i:{1,2}) {
            list.push_back({.id=autonomous_object_id(AutonomousKind::Gate,i),.kind=AutonomousKind::Gate,
                .point=at(i==1?-14:0),.team=i==1?1:0,.knowledge=AutonomousKnowledge::Public,
                .interactable=true,.use_radius=30.,.approach=at(i==1?-22:12)});
        }
    },[&](Handle,Handle,std::uint64_t,ai::Credit){++uses;return true;},
      [&](Handle){return AutonomousMatchContext{.staging=staging};});
    const auto fighter=world.spawn(profiles.at(role).base,0,at(-10.),0,ActorRole::Field);
    require(fighter && world.set_tactical_order(fighter,at(-10.),0,0,true,TacticalOrder::Combat::Adaptive),
            "Staging deployment failed");
    const auto start=world.inspect(fighter)->position;
    for(unsigned k=0;k<12;++k)world.step();
    require(!decisions && space.dist(start,world.inspect(fighter)->position)<.01,"A non-battle ran the staging policy");
    staging=true;
    for(unsigned k=0;k<28;++k)world.step();
    require(learner.settle() && decisions && !misbound,"Wrong departure frame or staging goal");
    require(!illegal && !uses && !world.stats().shots && !world.stats().melee,
            "A staging observation enabled combat, interaction or mounts");
    require(space.dist(at(0),world.inspect(fighter)->position)<8.5,"A staging decision failed to approach the gate");
    const auto *seen=world.autonomous_scene(fighter);
    require(seen && seen->goal,"Staging pilot never chose a real gate");
    learner.end_world();
    auto gate_test=create(role);
    auto &motor=gate_test->weights.departure.bias;
    gate_input->observation.self[net::GateOpen]=1;
    for(bool road:{false,true}) {
        motor={1,1,0,0,.31f,.52f,0,road?1.f:-1.f};
        net::Decision d;
        const auto output=net::predict(*gate_test,*gate_input,d);
        require(d.plan==2 && (output.request_logits[ai::AutoFollowRoute]>0)==road &&
                (road ? std::abs(output.heads[1])==0 : std::abs(output.heads[1])>.5f),
                "Departure branch mixed a residual steering command into route following");
    }
}
void slope_survey(const std::filesystem::path &root) {
    using namespace curved;
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    MapRecipe recipe;
    recipe.id="field:slope";recipe.name="Slope";recipe.radius=56;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.layout=TerrainLayout{.height=+[](double,double north) {
        return 8.-1.22*std::clamp(north,-3.,3.);
    },.trail=+[](double,double){return 0.;}};
    recipe.layout->grass_blades=false;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-32.});
    Terrain terrain(recipe,246002,128,49);
    const auto &h=terrain.space();
    World world(catalog,terrain,false,12,{},false);
    world.ai=world.combat=false;world.reinforce_rate=0;
    const auto start=terrain.surface(h.from_fermi(0.,0.));
    const auto body=world.spawn("core:archer",0,terrain.surface(h.from_fermi(0.,-10.)));
    require(body && world.possess(body) && world.relocate_actor(body,start),"Could not set up slope");
    const double radius=catalog.units.at("core:archer").radius;
    require(!world.supported(start,radius) && terrain.ground_contact(start),
            "Survey fixture needs a real steep slope outside path support");
    Actor probe{};
    probe.position=start;probe.yaw=0;
    auto input=std::make_unique<ai::AutonomousInput>();
    auto &o=input->observation;
    ai::SenseRequest request{};request.kind=ai::SenseKind::Floor;
    auto &reply=probe.combat_terrain.emplace();
    reply.tick=52;reply.request=request;
    o.self[net::GateOpen]=1;
    o.self[net::TerrainKind]=float(request.kind);
    for(auto status:{ai::TerrainReply::Ready,ai::TerrainReply::NoSupport,ai::TerrainReply::Busy,
                     ai::TerrainReply::OutOfRange,ai::TerrainReply::Pending,ai::TerrainReply::Stale}) {
        o.self[net::TerrainStatus]=float(reply.status=status);
        const bool admitted=status==ai::TerrainReply::Ready || status==ai::TerrainReply::NoSupport;
        require(field_floor::fresh(probe,o,request,52)==admitted &&
                !field_floor::fresh(probe,o,request,53),"Incorrect survey freshness");
    }
    reply.status=ai::TerrainReply::Ready;
    require(!field_floor::fresh(probe,o,request,52),"A stale view of a floor result triggered a new survey");
    o.self[net::TerrainStatus]=float(reply.status);
    o.self[net::GateOpen]=0;o.self[ai::AutoContextBegin]=1;
    require(field_floor::fresh(probe,o,request,52),"An active trip required a deployment gate");
    o.self[ai::AutoContextBegin]=0;
    require(!field_floor::fresh(probe,o,request,52),"No goal or deployment still supplied a floor ring");
    field_floor::survey(world,probe,radius,o,[](auto,auto,double){return false;});
    require(o.self[net::footing_sample] && o.self[net::footing_near] && o.self[net::footing_far] &&
            !o.self[net::footing_near+4] && !o.self[net::footing_far+4],
            "The downhill path must be directional");
    PlayerIntent input_down{};
    input_down.facing=true;input_down.north=1;
    world.player_intent(input_down);
    for(unsigned i=0;i<23;++i)world.step();
    const auto end=world.inspect(body)->position;
    std::cout<<"Downhill survey travel "<<h.dist(start,end)<<" drop "<<h.height(start)-h.height(end)<<'\n';
    require(h.height(start)-h.height(end)>.9 && h.dist(start,end)>1.65,
            "The measured downhill direction did not permit real movement");
}

void volunteer_posts(const std::filesystem::path &root) {
    using namespace curved;
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    MapRecipe recipe;
    recipe.id="field:consult";recipe.name="Consult";recipe.radius=56;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
    recipe.layout->grass_blades=false;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-32.});
    Terrain terrain(recipe,246001,128,49);
    const auto &space=terrain.space();
    const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
    for(const bool ask:{false,true}) {
        auto bank=create(role);
        auto &w=bank->weights;
        w.rank.out.bias={-4,3};
        w.plan.out.bias={-4,-4,10};
        w.consult.bias={ask?1.f:0.f};
        // This probe steers to the first post. With a reply that a friend
        // is also there, steer to another open post instead.
        w.dispatch.weights[0][2]=.25f;
        w.balance.weights[0][8]=1.f;
        bank->digest=net::parameter_digest(w);
        auto banks=roster();banks[role]=bank;
        unsigned read=0,calls=0,asks=0,changed=0,invalid=0;
        const auto observe=[&](const ai::AutonomousInput &in,const ai::AutonomousOutput &,const net::Decision &d) {
            ++calls;
            const auto &o=in.observation;
            asks+=d.consult_team;
            if(d.consult_team && !o.self[net::CanConsult])++invalid;
            bool has_reply=false;
            for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
                const auto &r=o.objects[i];
                if(!r[net::TeamReply])continue;
                if(!r[net::MappedPost] || r[net::Peers]>1 || r[net::Claimed]>r[net::Peers] ||
                   r[net::SameRole]!=r[net::Claimed] || r[net::Arrived]>r[net::Claimed])++invalid;
                has_reply=true;
            }
            read+=has_reply;
            if(has_reply && d.goal<ai::autonomous_objects && o.objects[d.goal][net::PostForward]>20)++changed;
        };
        ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks),observe),net::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(true);world.attach_combat_ai(&learner);
        world.set_autonomous_object_handlers([&](Handle h,Handle,std::vector<AutonomousObject> &list){
            const int team=world.inspect(h)->faction;
            list.push_back({.id=autonomous_object_id(AutonomousKind::Gate,team+1),.kind=AutonomousKind::Gate,
                .point=at(0,-35.),.team=team,.knowledge=AutonomousKnowledge::Public,
                .breached=true,.approach=at(0,-31.)});
            for(int j=0;j<3;++j)
                list.push_back({.id=autonomous_object_id(AutonomousKind::Site,j+1),.kind=AutonomousKind::Site,
                    .point=at(0,-29.+j*32.),.knowledge=AutonomousKnowledge::Public});
        });
        const auto spawn=[&](double x,int team) {
            const auto h=world.spawn(profiles.at(role).base,team,at(x,team?-4:-23),0,ActorRole::Field);
            require(h && world.set_tactical_order(h,at(x,team?-4:-23),0,0,true,TacticalOrder::Combat::Adaptive),
                    "Volunteer spawn failed");
            return h;
        };
        const auto self=spawn(-3,0),friend_=spawn(3,0),foe=spawn(-3,1);
        for(unsigned i=0;i<135;++i)world.step();
        auto *a=world.autonomous_scene(self),*b=world.autonomous_scene(friend_),*c=world.autonomous_scene(foe);
        const auto &stats=world.autonomous_objective_stats();
        std::cout<<"Team inquiry "<<ask<<" choices "<<calls<<" requests "<<asks<<" read "<<read
                 <<" changes "<<changed<<" reports "<<stats.team_reports<<'\n';
        require(learner.settle() && calls && a && b && c && !invalid,"Invalid coverage packets");
        if(ask) {
            require(asks>=6 && asks<=12 && read && changed && stats.team_reports &&
                    a->team.peers==1 && b->team.peers==1 && c->team.peers==0 &&
                    a->team.earlier+b->team.earlier==1,"Missing roll call or cross-team leak");
            require(world.damage_actor(friend_,1000),"Could not retire volunteering pilot");
            for(unsigned i=0;i<82;++i)world.step();
            a=world.autonomous_scene(self);
            require(a && a->team.peers==0,"Dead pilot remained in the next roll call");
            for(const auto &s:a->team.sites)require(!s.claimed,"Stale claim survived death");
        } else require(!asks && !read && !changed && !stats.team_requests &&
                       !a->team.peers && !b->team.peers && !c->team.peers,"Silent pilots received reports");
        learner.end_world();
    }
}
void native_route(const std::filesystem::path &root) {
    using namespace curved;
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    MapRecipe recipe;
    recipe.id="field:survey";recipe.name="Survey";recipe.radius=48;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
    recipe.layout->grass_blades=false;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-27.});
    Terrain terrain(recipe,8714299,128,49);
    const auto &space=terrain.space();
    const auto at=[&](double z){return terrain.surface(space.from_fermi(0.,z));};
    auto bank=create(role);
    auto &w=bank->weights;
    w.probe.out.bias.fill(0);
    w.probe.out.bias[unsigned(ai::SenseKind::Route)]=10;
    // Movement is a function of the route length alone. No held action,
    // route-following command, teacher, or script moves this pilot.
    w.travel.l1.weights[0][20]=3;w.travel.l2.weights[0][0]=2;w.travel.out.weights[2][0]=3;
    bank->digest=net::parameter_digest(w);
    auto banks=roster();banks[role]=bank;
    unsigned decisions=0,asked=0,pending=0,answers=0,stale=0;
    bool moved_early=false,used_length=false;
    const auto observe=[&](const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const net::Decision &d){
        const auto &s=in.observation.self;++decisions;
        asked+=d.probe==ai::SenseKind::Route;
        if(s[net::TerrainKind]==float(ai::SenseKind::Route)) {
            stale+=s[net::TerrainStatus]==float(ai::TerrainReply::Stale);
            pending+=s[net::TerrainStatus]==float(ai::TerrainReply::Pending);
            if(s[net::TerrainStatus]==float(ai::TerrainReply::Ready) && s[net::RouteLength]>5) {
                ++answers;
                used_length|=d.traveling[20]>0 && out.heads[1].real()>.25f;
            }
        }
        moved_early|=!answers && out.heads[1].real()!=0;
    };
    ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks),observe),net::frozen_options());
    learner.mode(ai::Mode::Frozen);
    World world(catalog,terrain,false,24,{},false);
    world.reinforce_rate=0;world.ai=world.combat=true;
    world.set_fast_forward(true);
    world.attach_combat_ai(&learner);
    const auto goal=at(9.);
    world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<curved::AutonomousObject> &list){
        list.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                        .point=goal,.team=0,.knowledge=AutonomousKnowledge::Public,.interactable=true,.use_radius=1.5});
    });
    const auto actor=world.spawn(profiles.at(role).base,0,at(-9.),0,ActorRole::Field);
    require(actor && world.set_tactical_order(actor,at(-9.),0,0,true,TacticalOrder::Combat::Adaptive),
            "Route test deployment failed");
    const auto origin=world.inspect(actor)->position;
    for(unsigned i=0;i<90;++i)world.step();
    require(learner.settle() && !learner.stats().missed && decisions && asked &&
            learner.stats().sense_requests[unsigned(ai::SenseKind::Route)]==asked,"Native route request never dispatched");
    std::cout<<"route test requests="<<asked<<" pending="<<pending<<" ready="<<answers<<" stale="<<stale<<'\n';
    require(pending && answers && !stale,"Terrain queue discarded the pilot's active route request");
    require(!moved_early && used_length && world.inspect(actor) &&
            space.dist(origin,world.inspect(actor)->position)>.25,"Route reply failed to reach the actual motor controls");
    learner.end_world();
}
void swimming_route(const std::filesystem::path &root) {
    using namespace curved;
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    MapRecipe recipe=catalog.maps.front();
    recipe.id="field:ford";recipe.name="Ford";recipe.radius=53;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.water_level=1.5;recipe.rivers=1;recipe.rolling_hills=recipe.crypt=false;
    recipe.buildings.clear();recipe.keep_cellar.reset();
    recipe.layout=TerrainLayout{.height=+[](double x,double z){
        return .1+1.9*std::clamp((std::hypot(x,z)-14.)/10.,0.,1.);
    },.trail=+[](double,double){return 0.;}};
    recipe.layout->water_region=+[](double,double){return 1.;};
    recipe.layout->water_elevation=+[](double,double){return 1.5;};
    recipe.layout->shallow_depth=+[](double,double){return 2.15;};
    recipe.layout->grass_blades=false;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-31.});
    Terrain terrain(recipe,8714299,128,49);
    const auto &space=terrain.space();
    const auto at=[&](double z){return terrain.surface(space.from_fermi(0.,z));};
    const auto base=profiles.at(role).base;
    const double radius=catalog.units.at(base).radius;
    for(bool obstruct:{false,true}) {
        auto bank=create(role);
        auto &w=bank->weights;
        w.plan.out.bias={-8,-8,8};
        w.travel.out.bias[4+ai::AutoFollowRoute]=6;
        // A positive failure receipt is the only source of rightward motion.
        w.travel.l1.weights[0][13]=3;w.travel.l2.weights[0][0]=2;w.travel.out.weights[3][0]=3;
        unsigned retry=0;
        auto watch=[&](const ai::AutonomousInput &in,const auto &,const auto &){
            retry+=in.observation.self[ai::AutoAbilityBegin+37]>0;
        };
        bank->digest=net::parameter_digest(w);
        auto banks=roster();banks[role]=bank;
        ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks),watch),net::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(true);world.attach_combat_ai(&learner);
        world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &list){
            list.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                            .point=at(10.),.team=0,.knowledge=AutonomousKnowledge::Public});
        });
        const auto start=at(-8.);
        const auto pilot=world.spawn(base,0,start,0,ActorRole::Field);
        const auto obstacle=at(-8.+2*radius+.012);
        const auto body=world.spawn(base,0,obstruct?obstacle:at(-11.),0,ActorRole::Field);
        require(pilot && body && world.set_ai(body,false) && world.relocate_actor(pilot,start) &&
                world.relocate_actor(body,obstruct?obstacle:at(-11.)),"Ford pilot and stationary swimmer");
        unsigned accepted=0,wet=0;
        double clearance=100;
        for(unsigned tick=0;tick<62;++tick) {
            world.step();
            const auto &a=*world.inspect(pilot);
            wet+=a.water.swimming();
            accepted+=bool(a.autonomous_outcome.accepted_triggers&(1u<<ai::AutoFollowRoute));
            clearance=std::min(clearance,space.dist(a.position,world.inspect(body)->position));
        }
        const auto now=world.inspect(pilot)->position;
        const auto travel=space.dist(now,start);
        const double across=std::abs(space.fermi(now)[0]);
        std::cout<<"Ford obstruction "<<obstruct<<" accepted "<<accepted<<" swimming "<<wet
                 <<" feedback "<<retry<<" displacement "<<travel<<" lateral "<<across<<'\n';
        require(wet>50 && accepted && clearance>2*radius-.001,"Swimming route must retain collision checks");
        require(obstruct ? retry && across>.8 : !retry && travel>3. && across<.01,
                "A stalled swimming route must report failure and allow a learned escape");
        learner.end_world();
    }
}
void stride(const std::filesystem::path &root) {
    using namespace curved;
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");
    constexpr auto wall="field:stride";
    catalog.visuals.emplace(wall,VisualRecipe{wall,{{.primitive=Primitive::Box,
        .center={0,1.7f,0},.size={10,3.4f,1},.solid=true}}});
    MapRecipe recipe;
    recipe.id="field:stride";recipe.name="Stride";recipe.radius=54;
    recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
    recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
    recipe.layout->grass_blades=false;
    for(unsigned t=0;t<catalog.factions.size();++t)
        recipe.layout->homes.push_back({(double(t)-2.)*6.,-31.});
    Terrain terrain(recipe,8714299,128,49);
    const auto &space=terrain.space();
    const auto at=[&](double z){return terrain.surface(space.from_fermi(0.,z));};
    const std::array walls{PropPlacement{wall,"Wall",at(0),.0,1.,-1,true}};
    const auto start=at(-19.),end=at(18.);
    {
        World world(catalog,terrain,false,12,{},false);
        world.ai=false;world.reinforce_rate=0;
        require(world.set_relation(0,1,-1),"Missing opposition in kill fixture");
        MatchDefinition rules;
        rules.id="field:credit";rules.name="Credit";rules.capabilities={"kills"};
        rules.control.teams=unsigned(catalog.factions.size());rules.control.sites=0;
        rules.control.limit=900;rules.control.cap=5;
        rules.control.intervals={30};rules.control.income={0};
        rules.preparation=0;
        unsigned lethal=0, hits=0;
        {
            PackMatchSession match(world,rules);
            world.observe_actor_damage([&](const ActorDamage &event){
                require(event.victim_faction==1 && event.victim_role==ActorRole::Field &&
                        event.lethal==!world.inspect(event.victim),"Damage observer lost the victim at death");
                ++hits;lethal+=event.lethal;
            });
            world.step();match.advance();
            const auto body=world.spawn(profiles.at(role).base,1,start);
            require(body && world.damage_actor(body,1,0),"Failed to land a nonlethal hit");
            world.step();match.advance();
            require(match.view().scores[0]==0,"Nonlethal hit produced a point");
            require(world.damage_actor(body,1000,0) && !world.inspect(body),"Failed to dispatch a lethal hit");
            world.step();match.advance();
            const auto notices=match.notifications();
            require(match.view().scores[0]==1 && lethal==1 && hits==2 &&
                std::ranges::count_if(notices,[](const auto &n){return n.kind=="kill" && n.team==0;})==1 &&
                std::ranges::count_if(notices,[](const auto &n){return n.kind=="death" && n.team==1;})==1,
                "Match and training observer must both receive the same committed death");
            const auto accident=world.spawn(profiles.at(role).base,1,end);
            require(accident && world.damage_actor(accident,1000),"Environmental death failed");
            world.step();match.advance();
            require(match.view().scores[0]==1 && lethal==2,"Environmental death produced a hostile kill");
        }
        const auto later=world.spawn(profiles.at(role).base,1,at(3.));
        require(later && world.damage_actor(later,1,0) && hits==4,"Session release erased an independent recorder");
    }
    for (bool request:{false,true}) {
        auto bank=create(role);
        bank->weights.travel.out.bias[4+ai::AutoFollowRoute]=request?6:-6;
        bank->digest=net::parameter_digest(bank->weights);
        auto banks=roster();banks[role]=bank;
        ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks)),net::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,walls,false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(true);world.attach_combat_ai(&learner);
        world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &list){
            list.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                            .point=end,.team=0,.knowledge=AutonomousKnowledge::Public});
        });
        const auto actor=world.spawn(profiles.at(role).base,0,start,0,ActorRole::Field);
        require(actor && world.set_value(actor,Value::MoveSpeed,18) &&
                !world.visible_at(space.offset(start,0,1.2,0),space.offset(end,0,1.2,0)),"Route fixture needs real cover");
        auto previous=world.inspect(actor)->position;
        double path=0,peak=0;
        unsigned followed=0;
        for(unsigned i=0;i<230;++i) {
            world.step();
            const auto *a=world.inspect(actor);
            if(!a || !a->values.alive())throw std::runtime_error("Lost route pilot");
            const auto delta=space.dist(previous,a->position);
            path+=delta;peak=std::max(peak,delta);
            previous=a->position;
            followed+=bool(a->autonomous_outcome.accepted_triggers&(1U<<ai::AutoFollowRoute));
        }
        std::cout<<"Route stride "<<request<<" accepted "<<followed<<" length "<<path<<" peak "<<peak
                 <<" remaining "<<space.dist(previous,end)<<'\n';
        require(learner.settle() && !learner.stats().missed && !learner.training_updates(),"Invalid route inference");
        if(request) {
            require(followed && peak>.45 && peak<.61 && path>space.dist(start,end)+.5 && space.dist(previous,end)<.40,
                    "A long stride missed a waypoint or never cleared the barrier");
        } else require(!followed && path<.01,"An unrequested route moved the pilot");
        learner.end_world();
    }
    // Start nose to nose with a still, friendly capsule. A route follower
    // must be able to yield before its ordinary 18-tick traffic retry.
    {
        auto bank=create(role);
        bank->weights.plan.out.bias={-8,-8,8};
        bank->weights.travel.out.bias[4+ai::AutoFollowRoute]=6;
        bank->digest=net::parameter_digest(bank->weights);
        auto banks=roster();banks[role]=bank;
        ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks)),net::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(true);world.attach_combat_ai(&learner);
        const auto destination=at(10.);
        world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &list){
            list.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                            .point=destination,.team=0,.knowledge=AutonomousKnowledge::Public});
        });
        const auto base=profiles.at(role).base;
        const double radius=catalog.units.at(base).radius;
        const auto actor=world.spawn(base,0,start,0,ActorRole::Field);
        const auto blocker=world.spawn(base,0,at(-19.+2*radius+.012),0,ActorRole::Field);
        require(actor && blocker && world.set_ai(blocker,false),"Route traffic needs a stationary body");
        require(world.relocate_actor(blocker,at(-19.+2*radius+.012)),"Traffic fixture requires exact contact");
        const auto mark=world.inspect(blocker)->position;
        double clearance=100,early=0;
        unsigned steps=0;
        for(unsigned tick=0;tick<420;++tick) {
            world.step();
            const auto *a=world.inspect(actor);
            if(!a || !world.inspect(blocker))throw std::runtime_error("Lost traffic fixture");
            clearance=std::min(clearance,space.dist(a->position,mark));
            if(a->autonomous_outcome.accepted_triggers&(1U<<ai::AutoFollowRoute))++steps;
            if(tick<17)early=std::max(early,space.dist(a->position,start));
        }
        const double gap=space.dist(world.inspect(actor)->position,destination);
        std::cout<<"Route traffic clearance "<<clearance<<" early "<<early<<" remaining "<<gap<<'\n';
        require(steps && early>.20 && clearance>2*radius-.001 && gap<.5 &&
                space.dist(world.inspect(blocker)->position,mark)<.01,"Failed to pass stationary traffic safely");
        learner.end_world();
    }
    // The same camouflaged archer walks or sprints on a real route.
    // Verify the native outcome, not just the requested button.
    for(bool sprint:{false,true}) {
        auto bank=create(role);
        bank->weights.travel.out.bias[4+ai::AutoFollowRoute]=6;
        bank->weights.travel.out.bias[4+ai::AutoSprint]=sprint?6:-6;
        bank->digest=net::parameter_digest(bank->weights);
        auto banks=roster();banks[role]=bank;
        ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(std::move(banks)),net::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(true);world.attach_combat_ai(&learner);
        world.set_autonomous_object_handlers([&](Handle,Handle,std::vector<AutonomousObject> &list){
            list.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                            .point=end,.team=0,.knowledge=AutonomousKnowledge::Public});
        });
        const auto actor=world.spawn(profiles.at(role).base,0,start,0,ActorRole::Field);
        require(actor && world.use_ability(actor,AbilitySlot::BothBumpers) && world.inspect(actor)->sneaking,
                "Archer could not enter camouflage");
        const double stamina=world.inspect(actor)->values.stamina();
        unsigned running=0;
        for(unsigned t=0;t<58;++t) {
            world.step();
            running+=bool(world.inspect(actor)->autonomous_outcome.accepted_triggers&(1u<<ai::AutoSprint));
        }
        const auto &body=*world.inspect(actor);
        const double distance=space.dist(start,body.position);
        require(distance>2 && body.sneaking!=sprint && bool(running)==sprint &&
                (body.values.stamina()<stamina)==sprint,
                "Native sprint must break concealment and spend stamina only when requested");
        std::cout<<"Concealed travel sprint "<<sprint<<" distance "<<distance<<" running "<<running<<'\n';
        learner.end_world();
    }
}
void aperture(const std::filesystem::path &root) {
    auto s=sample();
    auto &o=s.autonomous_observation;
    auto bank=create(role);
    auto &w=bank->weights;
    s.sense_contacts[2]=0;
    s.sense_contacts[10]=enemy;
    for(unsigned i=0;i<9;++i) {
        const auto id=enemy+1+i;
        s.autonomous_ids[i]=id;
        s.sense_contacts[19-i]=id;
        auto &r=o.objects[i];
        r=o.objects[slot];r[ai::AutoAge]=.6f;
        r[ai::AutoVisible]=r[ai::AutoFocusEligible]=0;
        o.typed.objects[i]=o.typed.objects[slot];
        o.typed.objects[i].identity=id;
    }
    net::Decision diag;diag.focus=slot;diag.sweep=net::Sweep::Forward;
    auto picture=net::attention::Picture(o,diag,1,0);
    require(picture.x[38]==0,"Pending sight refresh looked like a lost target");
    o.objects[8][ai::AutoAge]=1.2f;
    picture=net::attention::Picture(o,diag,1,0);
    require(picture.x[38]>0 && std::abs(picture.x[39]-.2f)<.001f,"Lost sight never prompted a rescan");
    o.objects[8][ai::AutoAge]=.6f;
    net::attention::choose(w,o,diag,1,0);
    require(diag.orientation==9 && !diag.attention.release_rows &&
            net::volume(diag.sweep,diag.attention).max_radius==48,"Disconnected search changed old policy");
    w.retention.out.bias={2.f};
    w.bearing.out.bias[7]=2;
    w.bearing.out.bias[3]=3; // Higher logit, but no evidence is present.
    w.attention.out.bias={0,0,.5f,.5f,-.5f,-.25f,.15f,-.18f,1,1};
    net::attention::choose(w,o,diag,1,0);
    require(diag.orientation==7 && diag.attention.release_rows==1 &&
            diag.attention_input[11]==1,"Lost saturating mask or admitted nonexistent cue");
    auto v=ai::decode_search_controls(ai::encode_search_volume(net::volume(diag.sweep,diag.attention)));
    require(v.farthest_first && v.highest_first && std::abs(v.min_radius-20)<.001 &&
            std::abs(v.max_radius-88)<.001 && std::abs(v.direction.imag()-1)<.001 &&
            std::abs(v.near_half_width-1.570796)<.0001 && std::abs(v.far_half_width-.864602)<.0001 &&
            std::abs(v.min_height+39)<.001 && std::abs(v.max_height-37.2)<.001,
            "Search failed to preserve axis, range, arc, height or order");
    auto protect=net::Decision{};protect.sweep=net::Sweep::Close;protect.queried=0;
    protect.focus=1;protect.goal=2;protect.skill_target=3;
    o.typed.objects[slot].current_focus=true;o.typed.objects[4].current_goal=true;
    net::attention::choose(w,o,protect,1,0);
    require(protect.attention.release_rows==(1u<<5),"Dropped previous, selected, requested or skill target");
    o.typed.objects[slot].current_focus=false;o.typed.objects[4].current_goal=false;
    auto under=o;
    under.objects[7][ai::AutoPresent]=0;
    net::Decision partial;partial.sweep=net::Sweep::Close;
    net::attention::choose(w,under,partial,1,0);
    require(!partial.attention.release_rows,"Discarded a contact with vacancies");
    auto banks=roster();
    bank->digest=net::parameter_digest(w);
    banks[role]=bank;
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},
        std::make_unique<net::Frozen>(banks),net::frozen_options());
    learner.mode(ai::Mode::Frozen);
    learner.tick(3,std::span(&s,1));
    const auto *choice=learner.last_choice(pilot);
    require(choice && choice->focus==enemy && choice->perception &&
            choice->perception->release_mask==(1u<<19) && choice->perception->contacts[19]==enemy+1 &&
            learner.stats().field_release_requests==1 && learner.stats().field_steered==1,
            "Typed release row was used as a physical contact slot");
    curved::Actor body{};
    body.combat_contacts.resize(ai::observed_contact_count);
    body.combat_search.field_enabled=true;
    body.combat_contacts[19].ref=enemy+2;
    curved::apply_contact_releases(body,*choice->perception);
    require(body.combat_contacts[19].ref==enemy+2 && !body.combat_search.released[19] &&
            !body.combat_search.field_released,"A replacement inherited an old release");
    body.combat_contacts[19].ref=enemy+1;
    curved::apply_contact_releases(body,*choice->perception);
    require(!body.combat_contacts[19].ref && body.combat_search.released[19]==enemy+1 &&
            body.combat_search.field_released==1,"The native slot did not open");
    curved::apply_contact_releases(body,{});
    require(!body.combat_search.released[19],"A release survived another search");
}

void approach() {
    auto b=create(role);
    b->weights.support.out.bias={.9f,.54f,-.12f};
    const auto step=[&](float side,float age,bool hidden,bool observed) {
        auto o=sample().autonomous_observation;
        for(unsigned i=0;i<3;++i) {
            o.objects[i]=o.objects[slot];
            o.typed.objects[i]=o.typed.objects[slot];
            o.typed.objects[i].identity=enemy+1+i;
            auto &r=o.objects[i];
            if(i<2) {
                r[ai::AutoRelation]=1;
                r[ai::AutoForward]=0;r[ai::AutoRight]=side*(7+i);
                r[ai::AutoVisible]=!hidden;
                r[ai::AutoObjectVelocityForward]=4;
                o.typed.objects[i].velocity_known=observed;
            } else {
                r[ai::AutoVisible]=age==0;r[ai::AutoAge]=age;
            }
        }
        std::complex<float> motion{2,0};
        net::Decision d;
        net::support::adjust(b->weights,o,d,motion);
        return std::pair{motion,d.support_input};
    };
    const auto [right,x]=step(1,0,false,true);
    const auto [left,y]=step(-1,.9f,false,true);
    require(right.imag()>.6f && right.real()>1.25f && left==std::conj(right) &&
            x[8]==.5f && y[8]==.5f && x[10]==1 && y[10]==1,"Mirrored approach or remembered pack failed");
    require(step(-1,1.f,false,true).first==std::complex<float>{2,0} &&
            step(1,0,true,true).first==std::complex<float>{2,0} &&
            step(1,0,false,false).second[8]==0,"Used stale threats, unseen allies or unmeasured speed");
}

void routing(const std::filesystem::path &root) {
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    std::vector<float> windows;
    auto observe=[&](const ai::AutonomousInput &i,const auto &,const auto &){windows.push_back(i.observation.self[net::GoalReady]);};
    ai::Learner learner(profiles,{},std::make_unique<net::Frozen>(roster(),observe),net::frozen_options());
    rejects([&]{learner.mode(ai::Mode::Learn);},"Read-only model entered Learn mode");
    learner.mode(ai::Mode::Frozen);
    learner.inspect_actor(pilot);
    auto s=sample();
    const auto call=[&](unsigned tick) {learner.tick(tick,std::span(&s,1));};
    call(3);
    const auto *choice=learner.last_choice(pilot);
    require(choice && choice->autonomous && choice->focus==enemy && choice->perception,
            "Physical identity, sweep or choice missing");
    require(choice->autonomous->pressed(ai::AutoPrimary) && !choice->autonomous->pressed(ai::AutoMount),
            "Independent control mask ignored");
    const auto reply=learner.take_sense_request(pilot);
    require(reply.kind==ai::SenseKind::Cover && reply.target==enemy &&
            learner.take_sense_request(pilot).kind==ai::SenseKind::None,"Probe rebound to wrong identity or sent twice");
    s.autonomous_observation.self[net::ProbeReady]=0;
    s.autonomous_observation.self[net::SearchReady]=0;
    call(6);
    require(!learner.last_choice(pilot)->perception && learner.take_sense_request(pilot).kind==ai::SenseKind::None,
            "Search cooldown bypassed");
    require(learner.stats().cpu_inferences==2 && !learner.stats().gpu_inferences &&
            !learner.training_updates() && !learner.stats().missed,"Unexpected inference path");
    require(learner.inspection() && learner.inspection()->layers.hidden.size()==48 &&
            learner.inspection()->layers.cell.size()==48,"Inspector used wrong recurrent stride");
    for(unsigned i=3;i<=11;++i)call(i*3);
    require(windows.size()==11 && windows.front()==1 && windows.back()==1 &&
            std::count(windows.begin(),windows.end(),0.f)==9,"Retained goal cadence changed");
    s.autonomous_ids[slot]=pilot;
    rejects([&]{call(36);},"Unmatched contact alias");
    s=sample();s.sense_contacts={};
    rejects([&]{call(12);},"Unbound request published");
}
}
int main(int argc,char **argv) try {
    require(argc==2,"Expected root");
    files();physical();evidence();information();survey();support(argv[1]);preparation();targeting();tactics();formation();planning_context();flag_goals();escorts();exchanges();movement();routing(argv[1]);
    preparation_gate(argv[1]);
    volunteer_posts(argv[1]);
    slope_survey(argv[1]);
    native_route(argv[1]);
    stride(argv[1]);
    swimming_route(argv[1]);
    epoch_pose();
    aperture(argv[1]);
    approach();
    detours();
    recovery();
    footing();
    std::cout<<checks<<" Field checks passed\n";
    return 0;
} catch(const std::exception &e) {
    std::cerr<<"After "<<checks<<" checks: "<<e.what()<<'\n';
    return 1;
}
