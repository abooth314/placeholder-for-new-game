// A spectator run of the real 15v15 battleground. No teleportation, placed
// targets, combat overrides or scripted pilot on a Field-controlled slot.
#include "measurement.hpp"
#include "match_batch.hpp"
#include "flight_record.hpp"
#include "release_audit.hpp"
#include "encounters.hpp"
#include "terrain_check.hpp"
#include "ai/field_query.hpp"
#include "app/route_gpu.hpp"
#include "route_trials.hpp"
#include "content/bot_profiles.hpp"
#include "content/matches_content.hpp"
#include "modes/coppermere/match.hpp"
#include "sim/actor_controls.hpp"
#include "sim/autonomous_objectives.hpp"
#include <charconv>
#include <chrono>
#include <cfenv>
#include <mutex>
#include <thread>
#include <utility>
#include <map>
#include <random>
#include <set>

namespace curved::field_lab {
namespace cp=coppermere;
using Clock=std::chrono::steady_clock;
using Counts=std::array<unsigned,2>;
using Distances=std::array<double,2>;
namespace {
double elapsed(Clock::time_point t) {return std::chrono::duration<double>(Clock::now()-t).count();}
J location(h3::Vec v) {return {v.t,v.x,v.y,v.z};}
struct Pilot {
    h3::Vec previous{};
    std::string role;
    bool seen=false;
    double travelled=0;
    unsigned goals=0;
    std::uint64_t goal=0;
};
struct CombatRecord {
    double dealt=0,taken=0,metres=0,riding=0;
    unsigned hits=0,kills=0,deaths=0;
    J json() const {
        return {{"dealt",dealt},{"taken",taken},{"metres",metres},{"riding",riding},
                {"hits",hits},{"kills",kills},{"deaths",deaths}};
    }
};
struct Transit {
    unsigned n=0,stationary=0,start=0,cast=0,ride=0,mount_during_cast=0,route_during_cast=0,
             move_during_cast=0,dismount_during_cast=0,stance=0,ride_toggle=0,ride_off=0,
             waiting=0,stuck=0,contested=0,competing=0,mixed=0,advancing=0,patient=0;
    unsigned swimming=0,swim_offer=0,swim_attempt=0,swim_accepted=0,swim_wait=0,start_follow=0;
    void add(const ai::AutonomousObservation &o,const ai::AutonomousOutput &out,const field::Decision &d) {
        const auto &s=o.self;
        const auto &x=d.traveling;
        const bool attempt=out.request_logits[ai::AutoMount]>0;
        const bool release=out.request_logits[ai::AutoDismount]>0;
        const bool route=out.request_logits[ai::AutoFollowRoute]>0;
        const bool stick=std::abs(out.heads[1])>field::idle_radius;
        const bool idle=std::hypot(s[ai::AutoVelocityForward],s[ai::AutoVelocityRight])<.1;
        const bool enemy=d.planning[13]>0;
        ++n;stationary+=idle;
        if(const auto mode=water::Mode(o.typed.self.water_mode);
           mode==water::Mode::Surface || mode==water::Mode::Submerged || mode==water::Mode::Struggling) {
            ++swimming;
            swim_offer+=s[ai::AutoMountAvailable]>0;
            swim_attempt+=attempt && s[ai::AutoMountAvailable]>0;
            swim_accepted+=bool(o.typed.self.accepted&(1U<<ai::AutoMount));
            swim_wait+=idle;
        }
        start_follow+=x[10] && attempt && route;
        contested+=enemy;
        competing+=enemy && d.plan==1;
        patient+=d.plan==1 && d.planning[3]>0;
        if(d.plan!=2 || !x[0])return;
        advancing+=enemy;
        mixed+=route && stick;
        start+=x[10] && attempt;
        waiting+=x[14]>0;
        stuck+=x[13]>0;
        stance+=idle && x[1]>1 && !x[9] && !route && !stick && !attempt;
        if(x[8]) {++ride;ride_toggle+=attempt;ride_off+=release;}
        if(x[9]) {
            ++cast;
            mount_during_cast+=attempt;
            dismount_during_cast+=release;
            route_during_cast+=route;
            move_during_cast+=stick;
        }
    }
    J json() const {
        return {{"n",n},{"stationary",stationary},{"starts",start},{"casts",cast},{"rides",ride},
            {"cast_toggle",mount_during_cast},{"cast_route",route_during_cast},{"cast_move",move_during_cast},
            {"cast_dismount",dismount_during_cast},{"ride_toggle",ride_toggle},{"ride_off",ride_off},
            {"swimming",swimming},{"swim_offer",swim_offer},{"swim_attempt",swim_attempt},
            {"swim_accepted",swim_accepted},{"swim_wait",swim_wait},{"start_follow",start_follow},
            {"rest_far",stance},{"waiting",waiting},{"failed",stuck},{"contested",contested},
            {"fight",competing},{"mixed",mixed},{"passing",advancing},{"treat",patient}};
    }
};
struct Journey {
    unsigned n=0, route=0,accepted=0,pending=0,failed=0,eligible=0,casting=0,mounted=0,mount=0;
    unsigned bounded_route=0,bounded_mount=0,nearest=0;
    double distance=0,excess=0,body=0,bounded_body=0,turn=0,bounded_turn=0;
    void add(const ai::AutonomousObservation &o,const ai::AutonomousOutput &out,const field::Decision &d,
             const field::Weights &weights) {
        const auto &goal=o.objects[d.goal];
        float range=goal[ai::AutoDistance],closest=range;
        for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
            const auto &r=o.objects[i];
            if(o.typed.objects[i].direction_known && r[ai::AutoPresent] && r[ai::AutoGoalEligible] &&
               r[ai::AutoRelation]<=0 && o.typed.objects[i].fine_kind==unsigned(AutonomousKind::Site))
                closest=std::min(closest,r[ai::AutoDistance]);
        }
        const auto &x=d.traveling;
        ++n;
        nearest+=range-closest<.05;
        distance+=range;excess+=range-closest;
        route+=out.request_logits[ai::AutoFollowRoute]>0;
        eligible+=bool(o.trigger_mask&(1U<<ai::AutoFollowRoute));
        accepted+=bool(o.typed.self.accepted&(1U<<ai::AutoFollowRoute));
        pending+=x[14]>0;failed+=x[13]>0;casting+=x[9]>0;mounted+=x[8]>0;
        mount+=out.request_logits[ai::AutoMount]>0;
        body+=std::abs(out.heads[1]);turn+=std::abs(out.heads[0].real());
        // Re-evaluate just the two long-distance coordinates of the travel
        // head on the same observations. These outputs never steer the game.
        auto limited=x;
        limited[1]=std::min(limited[1],54.f/32);
        limited[20]=std::min(limited[20],76.f/48);
        const auto prior=weights.travel(x),alt=weights.travel(limited);
        const auto bid=[&](unsigned i){return out.request_logits[i]+(alt[4+i]-prior[4+i]);};
        bounded_route+=bid(ai::AutoFollowRoute)>0;
        bounded_mount+=bid(ai::AutoMount)>0;
        bounded_turn+=std::abs(out.heads[0].real()+(alt[0]-prior[0]));
        bounded_body+=std::hypot(out.heads[1].real()+(alt[2]-prior[2]),out.heads[1].imag()+(alt[3]-prior[3]));
    }
    J json() const {
        return {{"n",n},{"route",route},{"eligible",eligible},{"accepted",accepted},{"pending",pending},
            {"failed",failed},{"casting",casting},{"mounted",mounted},{"mount",mount},{"nearest",nearest},
            {"distance",distance},{"excess",excess},{"body",body},{"turn",turn},
            {"bounded_route",bounded_route},{"bounded_mount",bounded_mount},
            {"bounded_body",bounded_body},{"bounded_turn",bounded_turn}};
    }
};
struct Record {
    field::Roster banks;
    bool diagnostics=false,collect=false;
    Encounters encounters;
    std::array<Journey,ai::classes> nearby{},distant{};
    std::map<RefId,Pilot> units;
    std::array<std::map<std::string,CombatRecord>,2> by_class;
    std::array<Transit,ai::classes> action{};
    std::array<std::set<RefId>,2> departed,controllers;
    Counts muster{},learned{},scripted{},changes{},kills{};
    Counts waiting_samples{},active_samples{};
    Counts takes{},defenses{},captures{};
    Distances moved{},damage{};
    std::array<std::set<std::string>,2> policies;
    std::array<std::map<std::string,unsigned>,2> starts;
    unsigned long long sequence=0;
    J events=J::array();
    J positions=J::array();
    J watch=J::array();
    unsigned watch_samples=0;
    bool audit_release=std::getenv("CURVED_RELEASE_AUDIT")!=nullptr;
    Information info;
    std::array<unsigned,3> plans{};
    std::array<unsigned,ai::classes> decisions{};
    std::array<unsigned,cp::site_count> goals{};
    unsigned uses=0,accepted=0;
    unsigned ready=0,gate=0,departing=0,cleared=0,waiting=0,route=0;
    unsigned can_ask=0,asked=0,advised=0,pairs=0,redirected=0,replanned=0;
    void decision(const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const field::Decision &d) {
        const auto &o=in.observation;
        info.read(o,d);
        if(audit_release && d.plan==1 && d.focus<ai::autonomous_actor_rows && d.fighting[12] &&
           d.fighting[1]>1.25f && out.request_logits[ai::AutoRelease]>0 && ++watch_samples%7==1) {
            auto item=release_audit(banks.at(in.model)->weights,out,d);
            item["focus"]=o.typed.objects[d.focus].identity;
            item["role"]=in.model;
            item["tracking"]=d.tracking;
            item["fighting"]=d.fighting;
            item["maneuver_inputs"]=d.maneuver;
            item["pressure_inputs"]=d.pressure;
            item["adaptation_inputs"]=d.adaptation;
            watch.push_back(std::move(item));
        }
        if(diagnostics)action.at(in.model).add(o,out,d);
        if(diagnostics || collect)encounters.record(in,out,d,collect);
        can_ask+=o.self[field::CanConsult]>0;
        asked+=d.consult_team;
        if(d.balance.back() && ++advised%53==1 && diagnostics) {
            // A shadow prediction with the very same memory and contacts,
            // withholding only the reply. No actor sees this prediction.
            auto silent=in;
            for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
                auto &r=silent.observation.objects[i];
                if(!r[field::MappedPost])continue;
                for(auto column:{field::TeamReply,field::Claimed,field::Ahead,field::Arrived,
                                 field::Peers,field::Earlier,field::SameRole,field::ReplyAge})r[column]=0;
            }
            field::Decision other;
            field::predict(*banks.at(in.model),silent,other);
            ++pairs;
            redirected+=other.goal!=d.goal;
            replanned+=other.plan!=d.plan;
        }
        ++plans.at(d.plan);
        ++decisions.at(in.model);
        const bool approach=o.self[field::GateSlot]>0.f;
        const bool chosen=approach && d.goal<ai::autonomous_objects && o.self[field::GateSlot]==float(d.goal+1);
        ready+=approach;
        gate+=chosen;
        departing+=chosen && d.plan==2;
        cleared+=chosen && o.self[field::GateDepth]>20;
        waiting+=chosen && !o.self[field::GateOpen];
        route+=chosen && out.request_logits[ai::AutoFollowRoute]>0;
        if(diagnostics && d.plan==2 && d.goal<ai::autonomous_objects && !chosen) {
            auto &band=o.objects[d.goal][ai::AutoDistance]>61.f?distant:nearby;
            band.at(in.model).add(o,out,d,banks.at(in.model)->weights);
        }
        if(d.goal<ai::autonomous_objects)
            for(unsigned site=0;site<goals.size();++site)
                goals[site]+=o.typed.objects[d.goal].identity==autonomous_object_id(AutonomousKind::Site,site+1);
        uses+=out.request_logits[ai::AutoUse]>0 && (o.trigger_mask&(1u<<ai::AutoUse));
        accepted+=bool(o.typed.self.accepted&(1u<<ai::AutoUse));
    }
    void notice(const cp::Match &match) {
        for(const auto &n:match.notices()) {
            if(n.sequence<=sequence)continue;
            sequence=n.sequence;
            if(n.cue==cp::Cue::Objective)++takes.at(n.team);
            if(n.cue==cp::Cue::Defense)++defenses.at(n.team);
            if(n.cue==cp::Cue::Capture)++captures.at(n.team);
            events.push_back({n.time,n.team,unsigned(n.cue),n.message});
        }
    }
    void sample(const cp::Match &match,const cp::Battlefield &map,const std::array<bool,2> &neural,bool detail) {
        const auto &w=match.world();
        const auto &s=map.terrain.space();
        const auto tick=match.now();
        if(detail)positions=J::array();
        for(const auto handle:w.actors()) {
            const auto *a=w.inspect(handle);
            if(!a || a->role!=ActorRole::Field || a->faction<0 || a->faction>=2)continue;
            const int t=a->faction;
            auto &p=units[handle.ref];
            if(!p.seen) {
                ++starts[t][a->base];
                p.role=a->base;
                p.previous=a->position;p.seen=true;
            }
            const double travel=s.dist(p.previous,a->position);
            p.travelled+=travel;
            moved[t]+=travel;
            if(diagnostics) {
                auto &detail=by_class[t][p.role];
                detail.metres+=travel;
                if(a->mount.riding())detail.riding+=travel;
            }
            p.previous=a->position;
            const auto progress=map.starts[t].progress(map.terrain,a->position);
            if(tick==cp::preparation_time-1 && progress>-9 && progress<0)++muster[t];
            if(tick<=cp::seconds(30) && progress>15)departed[t].insert(handle.ref);
            const bool learned=w.learned_controls(handle),script=w.externally_controlled(handle);
            check(a->controller!=Controller::Player && !(learned && script),"Mixed controllers on a soldier");
            if(a->ai && tick>0) {
                ++active_samples[t];
                waiting_samples[t]+=a->awaiting_route;
                check(learned==neural[t] && script!=learned,"Unexpected live pilot control source");
                learned?++this->learned[t]:++scripted[t];
                if(learned && a->autonomous_outcome.command_tick)controllers[t].insert(handle.ref);
                if(script)if(const auto report=w.actor_control_report(handle)) {
                    check(!report->failures,"Scripted pilot failed");
                    if(report->plans) {
                        policies[t].insert(report->policy);
                        controllers[t].insert(handle.ref);
                    }
                }
            }
            const auto goal=w.autonomous_goal(handle);
            if(goal && goal!=p.goal) {
                ++p.goals;
                ++changes[t];
            }
            p.goal=goal;
            if(detail) {
                int site=-1;
                for(unsigned j=0;j<cp::site_count;++j)if(goal==autonomous_object_id(AutonomousKind::Site,j+1))site=int(j);
                positions.push_back({{"team",t},{"ref",handle.ref},{"class",a->base},{"position",location(a->position)},
                    {"gate",progress},{"distance",p.travelled},{"health",a->values.health()},{"mounted",a->mount.traveling()},
                    {"site",site},{"goals",p.goals},{"ai",a->ai},{"learned",learned},
                    {"waypoint",a->waypoint},{"nodes",a->route.size()},{"waiting",a->awaiting_route},
                    {"queued",a->route_queued},{"speed",a->values.velocity},{"blocked",a->blocked_at},
                    {"target",a->path_request?location(*a->path_request):J(nullptr)},
                    {"move",{a->autonomous_outcome.move_forward,a->autonomous_outcome.move_right}},
                    {"walk",{a->autonomous_motion[0],a->autonomous_motion[1]}},{"mount_phase",unsigned(a->mount.phase)},
                    {"water",unsigned(a->water.mode)},{"swimming",a->water.swimming()},
                    {"passing",a->traffic_until},{"air",a->airborne},{"stair",bool(a->step_target)},
                    {"accepted",a->autonomous_outcome.accepted_triggers},{"path_failed",a->path_failed}});
            }
        }
    }
    J report(const cp::Match &match,const ai::Learner *learner,bool detailed) {
        const auto &w=match.world();
        const auto &stats=w.stats();
        const auto &scores=match.rules().scores();
        J sites=J::array();
        for(const auto &site:match.rules().sites())sites.push_back({site.owner,site.attacker,site.capture_at,site.revision});
        J result={{"tick",match.now()},{"phase",unsigned(match.phase())},{"complete",match.phase()==cp::Phase::Complete},
            {"world_digest",std::to_string(w.digest())},{"scores",{scores[0].resources,scores[1].resources}},
            {"sites",std::move(sites)},{"movement",moved},{"damage",damage},{"kills",kills},{"starts",starts},
            {"muster",muster},{"exits",{departed[0].size(),departed[1].size()}},
            {"controllers",{controllers[0].size(),controllers[1].size()}},{"learned_samples",learned},
            {"scripted_samples",scripted},{"policies",policies},{"assaults",takes},{"captures",captures},{"defenses",defenses},
            {"goals",goals},{"goal_changes",changes},{"plans",plans},{"decisions",decisions},
            {"consult",{{"available",can_ask},{"asked",asked},{"accepted",w.autonomous_objective_stats().team_requests},
                {"delivered",w.autonomous_objective_stats().team_replies},{"reports",w.autonomous_objective_stats().team_reports},
                {"advised",advised},{"pairs",pairs},{"redirected",redirected},{"replanned",replanned}}},
            {"departure",{{"observed",ready},{"selected",gate},{"travel",departing},
                {"beyond",cleared},{"closed",waiting},{"route",route}}},
            {"routing",{{"paths",stats.paths},{"failures",stats.path_failures},{"slices",stats.route_slices},
                {"finished",stats.route_completions},{"yields",stats.route_yields},{"peak",stats.peak_route_queue},
                {"detours",stats.traffic_detours}}},
            {"claims",w.autonomous_objective_stats().uses_accepted},{"use_requests",w.autonomous_objective_stats().use_requests},
            {"use_eligible_positive",uses},{"use_receipts",accepted},
            {"calls",match.incoming_calls()},{"hits",stats.hits},{"melee",stats.melee},{"shots",stats.shots},{"heals",stats.heals},
            {"lua_calls",stats.lua_calls},{"lua_errors",stats.lua_errors},{"errors",w.errors().size()},
            {"events",events},{"cpu",cpu(stats.cpu)}};
        if(detailed) {
            result["pilots"]=positions;
            const auto &m=stats.neural_mounts;
            result["mounts"]={{"starts",m.starts},{"completed",m.completions},{"cancelled",m.cancellations},
                              {"dismounted",m.dismounts}};
            for(unsigned t=0;t<2;++t)
                for(auto &[role,performance]:by_class[t])result["classes"][std::to_string(t)][role]=performance.json();
            for(auto role:field::roles)result["transit"][std::to_string(role)]=action[role].json();
            J failures=J::array();
            for(const auto &item:w.path_failure_details()) {
                const auto &land=w.terrain();
                const auto &space=land.space();
                bool walkable=false;
                const auto foot=land.surface(item.from,walkable);
                failures.push_back({{"actor",item.actor},{"tick",item.tick},{"reason",item.reason},
                    {"ground",land.ground_contact(item.from)},{"walkable",walkable},
                    {"elevation",space.height(item.from)},{"above",space.dist(item.from,foot)},
                    {"from",location(item.from)},{"requested",location(item.requested)},{"admitted",location(item.admitted)}});
            }
            result["failures"]=std::move(failures);
            if(learner)for(auto role:field::roles) {
                result["nearby"][std::to_string(role)]=nearby[role].json();
                result["distant"][std::to_string(role)]=distant[role].json();
            }
        }
        if(learner && detailed)result["encounters"]=encounters.report();
        if(learner && collect)result["examples"]=std::exchange(encounters.examples,J::array());
        if(learner) {
            const auto &s=learner->stats();
            result["field"]={{"inferences",s.cpu_inferences},{"missed",s.missed},{"updates",learner->training_updates()},
                {"roster",std::to_string(learner->digest())},{"information",info.json()},{"sweeps",s.field_sweeps},
                {"release_requests",s.field_release_requests},{"opened",w.stats().field_openings},
                {"native_sweeps",w.stats().field_sweeps},{"stale",w.stats().field_stale_releases},
                {"sector_cost_proxy",w.stats().field_sector_cost}};
        }
        const auto &routes=w.route_field_stats();
        result["routing"]["active_samples"]=active_samples;
        result["routing"]["waiting_samples"]=waiting_samples;
        result["routing"]["attempts"]=routes.lookups;
        result["routing"]["guided"]=routes.guided;
        result["routing"]["estimates"]=routes.estimates;
        result["routing"]["joins"]=routes.joins;
        result["routing"]["reused_edges"]=routes.reused_edges;
        result["routing"]["deferred"]=routes.deferred;
        result["routing"]["inspected"]=routes.inspected;
        result["routing"]["segment_hits"]=w.stats().cpu.static_segment_cache_hits;
        return result;
    }
};


void simulate(const Trial &job,const Catalog &source,const cp::Battlefield &map,Clock::time_point load,
              std::string_view speed,std::string_view guidance,std::future<RouteDevice> preparation,
              unsigned index=0,std::unique_lock<std::mutex> *opening=nullptr) {
    const auto &[models,side,duration,lineup,detail,collect]=job;
    const bool accelerated=guidance=="gpu" || guidance=="verify";
    const std::array<bool,2> active{side=="blue" || side=="both",side=="red" || side=="both"};
    check(active[0] || active[1] || side=="scripted","Invalid team");
    check(duration>0 && duration<=3600,"Invalid match duration");
    auto emit=[&](J row) {
        if(opening)row["case"]=index;
        const auto line=row.dump();
        static std::mutex output;
        std::lock_guard lock(output);
        std::cout<<line<<std::endl;
        check(bool(std::cout),"Cannot write match receipt");
    };
    LandscapeEvaluation scope(source.landscape_content);
    Catalog catalog=source;
    if(lineup) {
        // Swap deployment lanes only in this private run. Both sides
        // keep the same class totals, orders, rules, terrain and spawns.
        auto content_copy=std::make_shared<MatchesContent>(*catalog.matches_content);
        const std::string rules(bound_match_id(catalog,"coppermere:field"));
        auto &slots=content_copy->definitions.at(rules).tables.at("starting_roles");
        check(slots.size()==cp::roster_size,"Missing opening lineup");
        std::mt19937 rng(lineup);
        for(unsigned i=unsigned(slots.size());i>1;--i)
            std::swap(slots[i-1],slots[rng()%i]);
        catalog.matches_content=std::move(content_copy);
    }
    Record record;
    std::unique_ptr<ai::Learner> learner;
    if(active[0] || active[1]) {
        record.banks=field::load_roster(job.models);
        record.diagnostics=detail;
        record.collect=collect;
        auto backend=std::make_unique<field::Frozen>(record.banks,
            [&](const auto &i,const auto &o,const auto &d){record.decision(i,o,d);});
        learner=std::make_unique<ai::Learner>(bot_learning_profiles(catalog),fs::path{},std::move(backend),field::frozen_options());
        learner->mode(ai::Mode::Frozen);
    }
    const auto ready=Clock::now();
    auto device=accelerated?preparation.get():RouteDevice{};
    const double wait=elapsed(ready);
    if(accelerated && !device.compute)throw std::runtime_error(device.error);
    curved::field_lab::RouteTrials trials(device.compute.get());
    cp::Match match(catalog,map,false,{}, {.compute=trials.select(guidance=="verify"),.verify=guidance=="verify",.enabled=guidance!="basic"});
    trials.measure();
    if(opening)opening->unlock();
    auto &world=match.world();
    world.enable_native_timing(!opening);
    J route_device={{"requested",guidance}};
    if(guidance!="basic") {
        const auto &r=world.route_field_stats();
        check(r.graphs && (!accelerated || (r.gpu_graphs==r.graphs && r.fallback.empty())),"Unqualified route accelerator");
        route_device.update({{"device",r.device},{"graphs",r.graphs},{"nodes",r.nodes},{"edges",r.edges},
            {"goals",r.goals},{"verified",r.verified},{"setup",r.setup_seconds},
            {"device_start",device.startup_seconds},{"device_wait",wait},
            {"solve",r.solve_seconds},{"reference",r.reference_seconds}});
    }
    ai::FactionModes modes{};
    modes.fill(ai::Mode::Off);
    for(unsigned t=0;t<2;++t)if(active[t])modes[t]=ai::Mode::Frozen;
    if(learner)world.attach_combat_ai(learner.get(),modes);
    world.set_fast_forward(speed=="fast");
    Flights flights;
    flights.attach(world,detail);
    world.observe_actor_damage([&](const ActorDamage &hit) {
        if(hit.victim_role!=ActorRole::Field || hit.victim_faction<0 || hit.victim_faction>=2)return;
        if(hit.source_faction<0 || hit.source_faction>=2 || hit.source_faction==hit.victim_faction)return;
        const unsigned t=unsigned(hit.source_faction);
        record.damage[t]+=hit.applied;
        record.kills[t]+=hit.lethal;
        if(record.diagnostics) {
            const auto role=[&](RefId ref) {
                const auto found=record.units.find(ref);
                return found==record.units.end()?std::string("unknown"):found->second.role;
            };
            auto &attacker=record.by_class[t][role(hit.attacker)];
            auto &victim=record.by_class[hit.victim_faction][role(hit.victim.ref)];
            attacker.dealt+=hit.applied;
            ++attacker.hits;
            attacker.kills+=hit.lethal;
            victim.taken+=hit.applied;
            victim.deaths+=hit.lethal;
        }
    });
    match.watch();
    check(match.phase()==cp::Phase::Preparation,"Authorized spectator match failed to start");
    record.sample(match,map,active,true);
    J posts=J::array();
    for(const auto &o:map.objectives)posts.push_back(location(o.flag));
    emit(J{{"tick",0},{"side",side},{"fast",speed=="fast"},{"load_seconds",elapsed(load)},
        {"sites",posts},{"pilots",record.positions},{"route_device",route_device},{"lineup_seed",lineup},
        {"roster",learner?std::to_string(learner->digest()):""}});
    const auto start=Clock::now();
    double simulation=0;
    while(match.phase()!=cp::Phase::Complete && match.now()<cp::seconds(duration)) {
        const auto before=Clock::now();
        const auto previous=match.now();
        match.step();
        flights.sample(world);
        check(match.now()==previous+1,"Battleground skipped a simulation tick");
        simulation+=elapsed(before);
        record.notice(match);
        const auto tick=match.now();
        const bool final=match.phase()==cp::Phase::Complete || tick>=cp::seconds(duration);
        const bool snapshot=final || tick%cp::seconds(detail?5:15)==0;
        if(snapshot || tick%6==0 || tick==cp::preparation_time-1)
            record.sample(match,map,active,snapshot && detail);
        if(!snapshot)continue;
        auto receipt=record.report(match,learner.get(),detail);
        if(final)receipt["flights"]=flights.summary(world);
        if(detail)receipt["releases"]=flights.take();
        flights.collect(receipt);
        if(record.audit_release)receipt["long_release"]=std::exchange(record.watch,J::array());
        receipt["wall_seconds"]=elapsed(start);
        receipt["step_seconds"]=simulation;
        receipt["relative_speed"]=tick*limits::step/simulation;
        receipt["side"]=side;
        receipt["fast"]=speed=="fast";
        receipt["final"]=final;
        emit(std::move(receipt));
        check(!world.stats().lua_errors && world.errors().empty() && match.rules().script_error().empty(),"Battleground errors");
        if(learner)check(!learner->stats().missed && !learner->training_updates() && !record.info.unbound,
                         "Missed decision, training or unbound information request");
    }
    for(unsigned t=0;t<2;++t)if(duration>=30)
        check(record.controllers[t].size()>=cp::roster_size,"Incomplete opening roster coverage");
}

unsigned number(std::string_view value) {
    unsigned n=0;
    const auto [end,err]=std::from_chars(value.data(),value.data()+value.size(),n);
    check(err==std::errc() && end==value.end() && n,"Expected a positive number");
    return n;
}

// One immutable map, one independent World, Lua state and policy per trial.
// Open in input order to keep epoch assignment identical to serial execution.
void batch(const Catalog &catalog,const cp::Battlefield &map,unsigned threads,Clock::time_point load) {
    run_match_jobs(threads,[&](const Trial &job,unsigned i,std::unique_lock<std::mutex> &lock) {
        simulate(job,catalog,map,i?Clock::now():load,"fast","cpu",{},i,&lock);
    });
}

int run(int argc,char **argv) {
    if(argc==3 && std::string_view(argv[2])=="--terrain-check")return terrain_check(argv[1]);
    if(argc==3 && std::string_view(argv[2])=="--positions")return terrain_check(argv[1],true);
    if(argc==3 && std::string_view(argv[2])=="--footing")return terrain_check(argv[1],true,true);
    const bool many=argc==4 && std::string_view(argv[2])=="--batch";
    check(many || (argc>=5 && argc<=9),"Usage: curved_field_coppermere ROOT --batch THREADS | MODELS blue|red|both|scripted SECONDS [fast|paced] [detail] [basic|cpu|gpu|verify] [LINEUP_SEED]");
    const fs::path root=argv[1];
    const std::string speed=argc>=6?argv[5]:"fast";
    const bool detail=argc>=7 && std::string_view(argv[6])=="detail";
    const std::string guidance=argc>=8?argv[7]:"cpu";
    check(guidance=="basic" || guidance=="cpu" || guidance=="gpu" || guidance=="verify","Invalid route backend");
    check((speed=="fast" || speed=="paced") && (argc<7 || detail),"Invalid match options");
    const auto load=Clock::now();
    auto preparation=load_route_device(guidance=="gpu" || guidance=="verify");
    const auto assets=root/"assets";
    const auto content=fs::is_directory(assets/"coppermere")?assets/"coppermere":root/"src/modes/coppermere/content";
    auto catalog=load_catalog(assets,{},content,"coppermere:field");
    LandscapeEvaluation scope(catalog.landscape_content);
    const cp::Battlefield map(catalog);
    if(many)batch(catalog,map,number(argv[3]),load);
    else simulate({argv[2],argv[3],number(argv[4]),argc==9?number(argv[8]):0u,detail},catalog,map,load,
                  speed,guidance,std::move(preparation));
    return 0;
}
} // namespace
} // namespace curved::field_lab
int main(int argc,char **argv) try {
    return curved::field_lab::run(argc,argv);
} catch(const std::exception &e) {
    std::cerr<<e.what()<<std::endl;
    return 1;
}
