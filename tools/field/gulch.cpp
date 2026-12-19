// Exercise the actual ten-on-ten match. No target hints, shortened trips,
// control over the match clock or training updates in this spectator.
#include "measurement.hpp"
#include "flight_record.hpp"
#include "match_batch.hpp"
#include "ai/field_query.hpp"
#include "ai/field_relay.hpp"
#include "app/route_gpu.hpp"
#include "route_trials.hpp"
#include "content/bot_profiles.hpp"
#include "content/matches_content.hpp"
#include "modes/gulch/route_fields.hpp"
#include "sim/actor_controls.hpp"
#include "sim/autonomous_objectives.hpp"
#include <charconv>
#include <chrono>
#include <map>
#include <random>
#include <set>

namespace curved::field_lab {
namespace {
using Clock=std::chrono::steady_clock;
using Counts=std::array<unsigned,2>;
double elapsed(Clock::time_point t){return std::chrono::duration<double>(Clock::now()-t).count();}
unsigned number(std::string_view s) {
    unsigned v=0;
    const auto [end,err]=std::from_chars(s.data(),s.data()+s.size(),v);
    check(err==std::errc{} && end==s.data()+s.size(),"Expected an unsigned integer");
    return v;
}
J position(h3::Vec p) {return J::array({p.t,p.x,p.y,p.z});}

struct Watch {
    struct Visit {
        h3::Vec previous{};
        double travelled=0,ground_track=0;
        std::uint64_t goal=0;
        unsigned changes=0;
    };
    Information info;
    field::Roster weights{};
    J opening=J::object();
    std::map<RefId,Visit> visits;
    struct Rejection { unsigned count=0;std::string reason;h3::Vec point{}; };
    std::map<RefId,Rejection> rejected;
    std::array<std::map<std::string,unsigned>,2> reasons;
    std::array<std::set<RefId>,2> active;
    std::array<std::set<std::string>,2> policies;
    std::array<unsigned,ai::classes> decisions{};
    std::array<unsigned,3> plans{};
    Counts deployed{};
    Counts kills{},learned{},scripted{},native{},waiting{};
    std::array<double,2> damage{},movement{};
    J pilots=J::array();
    unsigned use=0,received=0,objectives=0,route=0,goal_changes=0,carrier=0,escort=0;
    std::array<unsigned,7> recovery{};
    unsigned available=0,asked=0,advised=0,pairs=0,redirected=0,replanned=0;
    unsigned corrections=0,surveys=0,steered=0;
    // Total non-carrier samples, no destination, home guard, far stand,
    // advancing, accompanying our carrier, pursuing theirs, other.
    std::array<unsigned,8> patrol{};
    void choose(const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const field::Decision &d) {
        const auto &o=in.observation;
        info.read(o,d);
        corrections+=!std::ranges::all_of(d.detour_bids,[](float x){return x==0;});
        surveys+=d.requested_footing;
        steered+=d.steered;
        if(d.patrol_active) {
            ++patrol[0];
            unsigned category=1;
            if(d.goal<ai::autonomous_objects) {
                const auto kind=AutonomousKind(o.typed.objects[d.goal].fine_kind);
                const bool friendly=o.objects[d.goal][ai::AutoRelation]>0;
                category=kind==AutonomousKind::Stand?unsigned(3-friendly):
                         kind==AutonomousKind::Flag && !friendly?4u:
                         kind==AutonomousKind::Carrier?unsigned(6-friendly):7u;
            }
            ++patrol[category];
            available+=o.self[field::CanConsult]>0;
            asked+=d.consult_team;
            if(d.patrol_reply && ++advised%61==1) {
                // Same observation and history with only the reply removed.
                // This second decision never reaches the game.
                auto silent=in;
                for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)
                    for(auto col:{field::TeamReply,field::Claimed,field::Ahead,field::Arrived,
                                  field::Peers,field::Earlier,field::SameRole,field::ReplyAge})
                        silent.observation.objects[i][col]=0;
                field::Decision other;
                field::predict(*weights.at(in.model),silent,other);
                ++pairs;
                redirected+=d.goal!=other.goal;
                replanned+=d.plan!=other.plan;
            }
        }
        if(d.recovery_active) {
            ++recovery[0];
            if(d.goal==ai::autonomous_none)++recovery[1];
            else if(d.recovery_bids[0]!=0) {
                const auto kind=AutonomousKind(o.typed.objects[d.goal].fine_kind);
                const auto friendly=o.objects[d.goal][ai::AutoRelation]>0;
                if(kind==AutonomousKind::Stand)++recovery[2+friendly];
                if(kind==AutonomousKind::Carrier)++recovery[4+friendly];
            } else ++recovery[6];
        }
        ++decisions.at(in.model);++plans.at(d.plan);
        if(decisions[in.model]==1) {
            // Isolate extrapolation at the range of a full map. Vary only
            // the range of the scene objects in an offline shadow packet.
            // The live command, physics, and the actor's memory stay intact.
            auto rows=J::array(), checks=J::array();
            const auto &bank=*weights.at(in.model);
            for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
                const auto &r=o.objects[i];
                if(!r[ai::AutoPresent])continue;
                const auto &facts=o.typed.objects[i];
                const auto x=field::relay_features(o,i,d.planning[12],d.planning[13],d.planning[14]);
                rows.push_back({{"slot",i},{"kind",facts.fine_kind},{"relation",r[ai::AutoRelation]},
                    {"range",r[ai::AutoDistance]},{"direction",facts.direction_known},{"state",facts.state_known},
                    {"eligible",r[ai::AutoGoalEligible]},{"relay",x},{"bids",field::relay_scores(bank.weights,x)}});
            }
            for(float limit:{32.f,64.f,96.f,128.f,1000.f}) {
                auto probe=in;
                for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
                    auto &r=probe.observation.objects[i];
                    if(r[ai::AutoDistance]<=limit)continue;
                    const auto factor=limit/r[ai::AutoDistance];
                    for(auto k:{ai::AutoForward,ai::AutoRight,ai::AutoUp})r[k]*=factor;
                    r[ai::AutoDistance]=limit;
                }
                field::Decision trial;
                field::predict(bank,probe,trial);
                checks.push_back({limit,trial.planning[5],trial.goal,trial.plan,trial.modes,trial.relay_bids});
            }
            opening[std::to_string(in.model)]={{"objects",rows},{"shadow",checks},{"planning",d.planning},
                {"travel",d.traveling},{"plan",d.plan},{"goal",d.goal},{"modes",d.modes},{"relay",d.relay}};
        }
        objectives+=d.goal<ai::autonomous_objects;
        use+=out.request_logits[ai::AutoUse]>0 && (o.trigger_mask&(1u<<ai::AutoUse));
        received+=bool(o.typed.self.accepted&(1u<<ai::AutoUse));
        route+=out.request_logits[ai::AutoFollowRoute]>0 && (o.trigger_mask&(1u<<ai::AutoFollowRoute));
        carrier+=d.escort[6]>0;
        escort+=d.escort[7]>0;
    }
    void sample(const gulch::Match &match,const gulch::Battlefield &map,const std::array<bool,2> &neural,bool detail) {
        const auto &w=match.world();
        const auto &h=map.terrain.space();
        if(detail)pilots=J::array();
        std::array<unsigned,2> counts{};
        for(auto id:w.actors()) {
            const auto *a=w.inspect(id);
            if(!a || a->faction<0 || a->faction>=2 || a->role!=ActorRole::Field)continue;
            const int t=a->faction;
            ++counts[t];
            auto [entry,new_actor]=visits.try_emplace(id.ref);
            auto &u=entry->second;
            const double moved=new_actor?0.:h.dist(u.previous,a->position);
            movement[t]+=moved;
            // Jumping in place is travel in 3D but cannot carry a flag
            // across the map. Keep a separate horizontal measurement.
            if(!new_actor)u.ground_track+=h.dist(h.ground(u.previous),h.ground(a->position));
            u.travelled+=moved;u.previous=a->position;
            const auto goal=w.autonomous_goal(id);
            if(goal && goal!=u.goal){++u.changes;++goal_changes;}
            u.goal=goal;
            const bool net=w.learned_controls(id),external=w.externally_controlled(id);
            check(a->controller!=Controller::Player && !(net && external),"Multiple soldier controllers");
            if(a->ai && match.phase()==gulch::Phase::Battle) {
                check(net==neural[t],"Unexpected Gulch controller");
                waiting[t]+=a->awaiting_route;
                if(net) {
                    ++learned[t];
                    if(a->autonomous_outcome.command_tick)active[t].insert(id.ref);
                } else if(external) {
                    ++scripted[t];
                    if(const auto report=w.actor_control_report(id)) {
                        check(!report->failures,"Gulch script failed");
                        if(report->plans) {
                            active[t].insert(id.ref);
                            policies[t].insert(report->policy);
                        }
                    }
                } else {
                    ++native[t];
                    active[t].insert(id.ref);
                }
            }
            if(!detail)continue;
            const auto &reject=rejected[id.ref];
            const auto next=w.route_waypoint(id);
            pilots.push_back({{"team",t},{"ref",id.ref},{"class",a->base},{"position",position(a->position)},
                {"ground_track",u.ground_track},{"next",next?position(*next):J(nullptr)},
                {"path_target",a->path_request?position(*a->path_request):J(nullptr)},
                {"path_tick",a->path_at},{"blocked_tick",a->blocked_at},{"traffic_until",a->traffic_until},
                {"step",bool(a->step_target)},{"follow",a->autonomous_motion},{"yaw",a->yaw},
                {"rejections",reject.count},{"last_rejection",reject.reason},{"refused",position(reject.point)},
                {"contact",a->contact_support},{"air",a->airborne},{"moving",a->moving},
                {"report",external?w.actor_control_report(id).value_or(ActorControlReport{}).reason:""},
                {"distance",u.travelled},{"goal",goal},{"changes",u.changes},{"learned",net},
                {"script",external},{"ai",a->ai},{"health",a->values.health()},{"mounted",a->mount.riding()},
                {"waiting",a->awaiting_route},{"path_failed",a->path_failed},{"nodes",a->route.size()},
                {"waypoint",a->waypoint},{"walk",{a->autonomous_outcome.move_forward,a->autonomous_outcome.move_right}},
                {"accepted",a->autonomous_outcome.accepted_triggers},
                {"stands",{h.dist(a->position,map.flags[t]),h.dist(a->position,map.flags[1-t])}}});
        }
        if(!match.now())deployed=counts;
        if(!match.now())check(counts[0]==gulch::roster_size && counts[1]==gulch::roster_size,"Incomplete troop deployment");
    }
    J summary(const gulch::Match &match,const ai::Learner *learner) const {
        const auto &s=match.stats();
        const auto &w=match.world();
        const auto &c=w.stats();
        const auto &r=w.route_field_stats();
        J failures=J::array();
        for(const auto &e:w.path_failure_details())
            failures.push_back({{"tick",e.tick},{"actor",e.actor},{"from",position(e.from)},
                                {"requested",position(e.requested)},{"admitted",position(e.admitted)},
                                {"reason",e.reason}});
        J flags=J::array();
        for(const auto &flag:match.flags())
            flags.push_back({{"state",unsigned(flag.state)},{"actor",flag.carrier.ref},{"point",position(flag.point)}});
        return {{"tick",match.now()},{"phase",unsigned(match.phase())},{"complete",match.phase()==gulch::Phase::Complete},
            {"world_digest",std::to_string(w.digest())},{"scores",match.scores()},{"flags",flags},{"takes",s.takes_by_team},
            {"muster",deployed},{"drops",s.drops},{"returns",s.returns_by_team},{"automatic",s.automatic_returns},{"respawns",s.respawns},
            {"pickups",s.pickups_by_team},{"controllers",{active[0].size(),active[1].size()}},
            {"learned_samples",learned},{"scripted_samples",scripted},{"native_samples",native},{"policies",policies},
            {"kills",kills},{"damage",damage},{"movement",movement},{"hits",c.hits},{"shots",c.shots},{"heals",c.heals},
            {"decisions",decisions},{"plans",plans},{"goal_changes",goal_changes},{"objectives",objectives},
            {"use",use},{"received",received},{"asked_route",route},{"carrier_seen",carrier},{"escort_seen",escort},
            {"recovery",recovery},
            {"patrol",patrol},{"consult",{{"available",available},{"asked",asked},
                {"accepted",w.autonomous_objective_stats().team_requests},
                {"delivered",w.autonomous_objective_stats().team_replies},
                {"reports",w.autonomous_objective_stats().team_reports},{"advised",advised},
                {"pairs",pairs},{"redirected",redirected},{"replanned",replanned}}},
            {"field",{{"information",info.json()},{"roster",learner?std::to_string(learner->digest()):""},
                {"sweeps",learner?learner->stats().field_sweeps:decltype(learner->stats().field_sweeps){}},
                {"release_requests",learner?learner->stats().field_release_requests:0},
                {"opened",w.stats().field_openings},{"native_sweeps",w.stats().field_sweeps},
                {"stale",w.stats().field_stale_releases},{"sector_cost_proxy",w.stats().field_sector_cost},
                {"inferences",learner?learner->stats().cpu_inferences:0},{"missed",learner?learner->stats().missed:0},{"updates",learner?learner->training_updates():0}}},
            {"routing",{{"attempts",r.lookups},{"guided",r.guided},{"estimates",r.estimates},{"waiting",waiting},
                {"joins",r.joins},{"reused_edges",r.reused_edges},
                {"deferred",r.deferred},{"inspected",r.inspected},
                {"segment_hits",c.cpu.static_segment_cache_hits},
                {"paths",c.paths},{"failures",c.path_failures},{"yields",c.route_yields}}},
            {"failures",failures},{"reasons",reasons},{"corrections",{corrections,surveys,steered}},
            {"lua_errors",c.lua_errors},{"errors",w.errors().size()},
            {"pilots",pilots},{"cpu",cpu(c.cpu)}};
    }
};
} // namespace

void simulate(const Trial &job,const Catalog &source,const gulch::Battlefield &map,Clock::time_point load,
              const std::string &backend,unsigned stride,std::future<RouteDevice> pending,
              unsigned index=0,std::unique_lock<std::mutex> *opening_lock=nullptr) {
    const auto &[models,side,duration,lineup,detail,collect]=job;
    check(!collect,"Unsupported Gulch training trace");
    auto emit=[&](J row) {
        if(opening_lock)row["case"]=index;
        row["fast"]=true;
        const auto line=row.dump();
        static std::mutex output;
        std::lock_guard lock(output);
        std::cout<<line<<std::endl;
        check(bool(std::cout),"Cannot write Gulch receipt");
    };
    const bool gpu=backend=="gpu" || backend=="verify";
    const std::array<bool,2> neural{side=="blue" || side=="both",side=="red" || side=="both"};
    check(duration>=15 && duration<=3600 && stride>0 && stride<=60,"Invalid timing");
    check(neural[0] || neural[1] || side=="scripted","Invalid Gulch team");
    check(gpu || backend=="basic" || backend=="cpu","Invalid guidance");
    Catalog catalog=source;
    LandscapeEvaluation scope(catalog.landscape_content);
    if(lineup) {
        // Only shuffle the existing class mix in this private copy.
        auto copy=std::make_shared<MatchesContent>(*catalog.matches_content);
        const std::string rules(bound_match_id(catalog,"gulch:timberline"));
        auto &slots=copy->definitions.at(rules).tables.at("starting_roles");
        check(slots.size()==gulch::roster_size,"Invalid opening lineup");
        std::mt19937 rng(lineup);
        for(unsigned i=unsigned(slots.size());i>1;--i)std::swap(slots[i-1],slots[rng()%i]);
        catalog.matches_content=std::move(copy);
    }
    Watch record;
    std::unique_ptr<ai::Learner> learner;
    if(neural[0] || neural[1]) {
        record.weights=field::load_roster(models);
        auto frozen=std::make_unique<field::Frozen>(record.weights,
            [&](const auto &in,const auto &out,const auto &d){record.choose(in,out,d);});
        learner=std::make_unique<ai::Learner>(bot_learning_profiles(catalog),fs::path{},std::move(frozen),field::frozen_options());
        learner->mode(ai::Mode::Frozen);
    }
    gulch::Match match(catalog,map);
    auto &w=match.world();
    const auto wait=Clock::now();
    auto device=gpu?pending.get():RouteDevice{};
    const double waited=elapsed(wait);
    if(gpu && !device.compute)throw std::runtime_error(device.error);
    curved::field_lab::RouteTrials trials(device.compute.get());
    if(backend!="basic")gulch::prepare_routes(w,map,trials.select(backend=="verify"),backend=="verify");
    trials.measure();
    const auto &routes=w.route_field_stats();
    check(!gpu || (routes.graphs && routes.gpu_graphs==routes.graphs && routes.fallback.empty()),
          "Gulch accelerator failed");
    if(opening_lock)opening_lock->unlock();
    w.enable_native_timing(!opening_lock);
    ai::FactionModes modes{};
    modes.fill(ai::Mode::Off);
    for(unsigned t=0;t<2;++t)if(neural[t])modes[t]=ai::Mode::Frozen;
    if(learner)w.attach_combat_ai(learner.get(),modes);
    w.set_fast_forward(true);
    Flights flights;
    flights.attach(w,detail);
    w.observe_path_failure([&](const Actor &a,const PathFailureDetail &e) {
        if(a.faction<0 || a.faction>1)return;
        auto &entry=record.rejected[e.actor];
        ++entry.count;
        entry.reason=e.reason;
        entry.point=e.requested;
        std::string label=e.reason;
        if(label=="unsupported_start") {
            if(a.airborne)label+="_air";
            else if(a.contact_support)label+="_contact";
            else if(map.terrain.ground_contact(e.from))label+="_slope";
        }
        ++record.reasons[a.faction][label];
    });
    w.observe_actor_damage([&](const ActorDamage &hit) {
        if(hit.victim_role!=ActorRole::Field || hit.victim_faction<0 || hit.victim_faction>1 ||
           hit.source_faction<0 || hit.source_faction>1 || hit.source_faction==hit.victim_faction)return;
        record.damage[hit.source_faction]+=hit.applied;
        record.kills[hit.source_faction]+=hit.lethal;
    });
    match.watch();
    check(match.phase()==gulch::Phase::Preparation,"No spectator match");
    record.sample(match,map,neural,true);
    J landings=J::array();
    const auto &space=map.terrain.space();
    const double radius=w.catalog().units.at(gulch::roles[0]).radius;
    for(int owner=0;owner<2;++owner) {
        const auto flag=map.flags[owner];
        for(auto point:{flag,map.hall_point(owner,0.,gulch::hall::floor,-9.8)}) {
            const auto surface=w.walking_surface(point,point,radius);
            landings.push_back({{"owner",owner},{"point",position(point)},
                {"clear",w.position_clear(point,radius)},{"supported",w.supported(point,radius)},
                {"landing",surface?J(position(*surface)):J(nullptr)},
                {"distance",surface?space.dist(*surface,flag):-1.}});
        }
    }
    const J opening={{"tick",0},{"load_seconds",elapsed(load)},{"lineup",lineup},{"lineup_seed",lineup},{"side",side},{"pilots",record.pilots},
        {"deployments",{position(w.deployment_position(0)),position(w.deployment_position(1))}},
        {"landings",landings},
        {"stands",{position(map.flags[0]),position(map.flags[1])}},{"roster",learner?std::to_string(learner->digest()):""},
        {"route_device",{{"requested",backend},{"device",routes.device},{"device_wait",waited},
            {"nodes",routes.nodes},{"edges",routes.edges},{"goals",routes.goals},{"verified",routes.verified},
            {"setup",routes.setup_seconds},{"solve",routes.solve_seconds},{"reference",routes.reference_seconds}}}};
    emit(opening);
    const auto start=Clock::now();
    double sim=0;
    bool inspected=false;
    while(match.phase()!=gulch::Phase::Complete && match.now()<gulch::seconds(duration)) {
        const auto before=Clock::now();
        const auto last=match.now();
        match.step();
        flights.sample(w);
        check(match.now()==last+1,"Gulch skipped a tick");
        sim+=elapsed(before);
        const bool final=match.phase()==gulch::Phase::Complete || match.now()>=gulch::seconds(duration);
        const bool snapshot=final || match.now()%gulch::seconds(stride)==0;
        if(snapshot || match.now()%6==0)record.sample(match,map,neural,snapshot && detail);
        if(!snapshot)continue;
        auto row=record.summary(match,learner.get());
        if(!inspected && match.phase()==gulch::Phase::Battle) {
            const auto pilot=w.actors().front();
            const auto r=w.catalog().units.at(w.inspect(pilot)->base).radius;
            for(const auto &seen:w.controller_objects(pilot)) {
                const auto &object=seen.object;
                if(object.kind!=AutonomousKind::Stand && object.kind!=AutonomousKind::Flag)continue;
                const auto point=object.approach.value_or(object.point);
                row["approaches"].push_back({{"owner",object.team},{"stand",object.kind==AutonomousKind::Stand},
                    {"point",position(point)},{"supported",w.supported(point,r)},
                    {"distance",space.dist(point,object.point)},{"reach",object.use_radius}});
            }
            inspected=true;
        }
        if(!record.opening.empty())row["opening"]=std::exchange(record.opening,J::object());
        if(final)row["flights"]=flights.summary(w);
        row["releases"]=flights.take();
        flights.collect(row);
        row["wall_seconds"]=elapsed(start);row["step_seconds"]=sim;
        row["relative_speed"]=match.now()*limits::step/sim;
        row["final"]=final;row["side"]=side;
        if(!detail) {
            row.erase("cpu");
            row.erase("pilots");
            row.erase("failures");
        }
        emit(std::move(row));
        check(w.errors().empty() && !w.stats().lua_errors &&
              match.policy_error().empty(),"Gulch receipt, script or simulation error");
        if(learner)check(!learner->stats().missed && !learner->training_updates() && !record.info.unbound,
                         "Missed decision, training or unbound information");
    }
    if(duration>=30)for(unsigned t=0;t<2;++t)
        check(record.active[t].size()>=gulch::roster_size,"Incomplete Gulch pilot coverage");
}

int gulch_trial(int argc,char **argv) {
    const bool batch=argc==4 && std::string_view(argv[2])=="--batch";
    check(batch || (argc>=5 && argc<=8),
          "Usage: curved_field_gulch ROOT --batch THREADS | MODELS blue|red|both|scripted SECONDS [basic|cpu|gpu|verify] [LINEUP] [STRIDE]");
    const auto load=Clock::now();
    const auto assets=fs::path(argv[1])/"assets";
    const std::string backend=argc>=6?argv[5]:"basic";
    auto pending=load_route_device(backend=="gpu" || backend=="verify");
    const auto catalog=load_catalog(assets,{},assets/"gulch","gulch:timberline");
    LandscapeEvaluation scope(catalog.landscape_content);
    const gulch::Battlefield map(catalog);
    if(batch) {
        run_match_jobs(number(argv[3]),[&](const Trial &job,unsigned i,std::unique_lock<std::mutex> &lock) {
            simulate(job,catalog,map,i?Clock::now():load,"cpu",job.detail?5:15,{},i,&lock);
        });
    } else {
        const Trial job{argv[2],argv[3],number(argv[4]),argc>=7?number(argv[6]):0,true};
        simulate(job,catalog,map,load,backend,argc>=8?number(argv[7]):5,std::move(pending));
    }
    return 0;
}
} // namespace curved::field_lab

int main(int argc,char **argv) try {
    return curved::field_lab::gulch_trial(argc,argv);
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
