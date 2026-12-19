#include "measurement.hpp"
#include "ai/typed_io.hpp"
#include "modes/pack_match.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <chrono>
#include <numbers>
#include <random>
#include <set>

namespace curved::field_lab {
namespace {
struct Participant {
    unsigned role{},team{};
    Handle handle;
    h3::Vec previous;
    double travelled=0,damage=0,lost=0;
    unsigned kills=0,decisions=0;
    bool dead=false;
    std::set<std::uint64_t> focus,goals;
    std::uint64_t script_calls=0,failures=0;
    std::string script;
};
struct Record {
    std::array<ai::AutonomousMemory,ai::classes> previous{};
    std::array<unsigned,3> plans{};
    std::array<unsigned,6> signals{};
    std::array<unsigned,3> carrying{},pursuing{},protecting{};
    unsigned observed_flags=0,seen_runner=0,seen_thief=0;
    struct Last {
        unsigned count=0,plan=0,switches=0,contest_changes=0,skill=field::ordinary,probe=0;
    };
    std::array<Last,ai::classes> last{};
    std::array<std::array<unsigned,ai::typed_requests>,ai::classes> accepted{},pressed{},eligible{},positive{};
    float closest_ratio=5;
    unsigned attacks_in_reach=0,armed_contacts=0;
    Information info;
    J trace=J::array();
    void observe(const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const field::Decision &d,bool detail) {
        // All Field lineups have at most one of each role. Never share memory
        // between roles or opposing factions.
        check(in.memory==previous.at(in.model),"Lost team recurrent continuity");
        previous.at(in.model)=out.memory;
        ++plans.at(d.plan);
        observed_flags+=d.escort[0]>0;
        seen_thief+=d.escort[6]>0;
        seen_runner+=d.escort[7]>0;
        if(d.escort[1])++carrying.at(d.plan);
        if(d.escort[8])++pursuing.at(d.plan);
        if(d.escort[10]>.5f)++protecting.at(d.plan);
        for(unsigned j=0;j<signals.size();++j)signals[j]+=d.equipment[j]>0;
        if(std::ranges::any_of(d.equipment,[](float x){return x>0;})) {
            closest_ratio=std::min(closest_ratio,d.fighting[0]);
            attacks_in_reach+=d.fighting[0]<=1.f;
            ++armed_contacts;
        }
        auto &entry=last.at(in.model);
        if(entry.count && entry.plan!=d.plan) {
            ++entry.switches;
            if(entry.plan && d.plan) ++entry.contest_changes;
        }
        ++entry.count;
        entry.plan=d.plan;entry.skill=d.skill;entry.probe=unsigned(d.probe);
        info.read(in.observation,d);
        const auto legal=ai::typed_request_mask(in.observation);
        for(unsigned j=0;j<ai::typed_requests;++j) {
            eligible[in.model][j]+=bool(legal&(1u<<j));
            positive[in.model][j]+=out.request_logits[j]>0 && bool(legal&(1u<<j));
            accepted[in.model][j]+=bool(in.observation.typed.self.accepted&(1u<<j));
            pressed[in.model][j]+=bool(in.observation.typed.self.requested&(1u<<j));
        }
        if(!detail)return;
        const auto &s=in.observation;
        trace.push_back({{"role",in.model},{"focus",d.focus},{"goal",d.goal},{"plan",d.plan},
            {"history",d.history},{"planning",d.planning},{"fighting",d.fighting},{"traveling",d.traveling},
            {"pressure",d.pressure},{"maneuver",d.maneuver},{"coordination",d.coordination},
            {"pursuit",d.pursuit},{"navigation",d.navigation},{"trajectory",d.trajectory},{"strategy",d.strategy},
            {"adaptation",d.adaptation},{"formation",d.formation},{"posture",d.posture},
            {"opportunity",d.opportunity},{"commitment",d.commitment},
            {"equipment",d.equipment},{"exchange",d.exchange},
            {"relay",d.relay},{"relay_bids",d.relay_bids},{"escort",d.escort},{"escort_bids",d.escort_bids},
            {"tactics",d.tactics},{"utility",d.utility},{"modes",d.modes},{"logits",out.request_logits},
            {"skill",d.skill},{"skill_target",d.skill_target},{"skill_input",d.skill_input},
            {"considered",d.considered},{"candidate",d.candidate},
            {"skill_output",d.skill_output},
            {"probe",unsigned(d.probe)},{"scan",unsigned(d.sweep)},{"admitted",s.self[field::Admitted]},
            {"seen",s.self[field::Confirmed]},{"probe_status",s.self[field::ReplyStatus]},
            {"terrain_status",s.self[field::TerrainStatus]},{"health",s.self[ai::AutoHealth]},
            {"requested",s.typed.self.requested},{"accepted",s.typed.self.accepted},
            {"look",{out.heads[0].real(),out.heads[0].imag()}},{"move",{out.heads[1].real(),out.heads[1].imag()}}});
    }
    J cadence() const {
        unsigned changes=0,contest=0;
        for(const auto &v:last) {changes+=v.switches;contest+=v.contest_changes;}
        return {{"plan_changes",changes},{"engage_travel",contest}};
    }
};
J point(h3::Vec p){return {p.t,p.x,p.y,p.z};}
}
void team(const Run &r,unsigned role) {
    const auto kind=r.task.substr(0,r.task.find('-'));
    const bool defend=kind=="defense" || kind=="recover";
    const bool contest=kind=="contest";
    const bool flags=contest && r.task.find("-flags")!=std::string::npos;
    const bool squad=kind=="squad" || contest;
    const bool control=kind=="hold" || kind=="reinforce" || kind=="split";
    const bool duel=kind=="duel" || kind=="cross";
    check(defend || squad || control || duel,"Unknown skirmish type");
    const bool spar=r.task.find("-spar")!=std::string::npos;
    const bool trio=r.task.find("-trio")!=std::string::npos;
    check(!spar || squad || duel,"An opposed exercise needs two active teams");
    check(!trio || squad,"Trios require a team exercise");
    // One lab process has one immutable asset root. Keep definitions across
    // training candidates. The mutable world is always constructed afresh.
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    const bool wall=r.task.find("-wall")!=std::string::npos;
    const bool flip=r.task.find("-reverse")!=std::string::npos;
    const bool focus=r.task.find("-range")!=std::string::npos;
    const bool tight=r.task.find("-tight")!=std::string::npos;
    check(!tight || (duel && !focus),"Tight starts are only for short-distance duels");
    const bool profile=r.task.find("-profile")!=std::string::npos;
    const bool pvp=r.task.find("-pvp")!=std::string::npos;
    const bool film=r.task.find("-film")!=std::string::npos;
    const bool fast=r.task.find("-paced")==std::string::npos;
    constexpr auto barrier="field:barrier";
    static const auto catalog=[&] {
        auto content=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(content);
        content.visuals.emplace(barrier,VisualRecipe{barrier,{{.primitive=Primitive::Box,
            .center={0,1.6f,0},.size={8,3.2f,1},.color={.3f,.4f,.5f},.solid=true}}});
        return content;
    }();
    for(unsigned index=0;index<r.count;++index) {
        const auto seed=(r.split<<30)|(r.seed+index);
        std::mt19937 random(seed);
        const auto variation=[&](double a){return a*(2.*random()/double(std::mt19937::max())-1.);};
        const double slope=variation(.20),shift=variation(2.25);
        const int axis=flip?-1:1;
        MapRecipe recipe;recipe.id="field:team";recipe.name="Field evaluation";
        recipe.radius=58;recipe.curvature_radius=128;recipe.generate_scenery=false;recipe.relief=0;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        recipe.layout->grass_blades=false;
        for(unsigned t=0;t<catalog.factions.size();++t)recipe.layout->homes.push_back({(double(t)-2.)*7.,-33.});
        Terrain terrain(recipe,seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        std::vector<PropPlacement> props;
        if(wall)props.push_back({barrier,"Cover",at(0,0),slope,1.,-1,true});
        auto record=std::make_unique<Record>();
        auto backend=std::make_unique<Instrument>(r,[&](const auto &i,const auto &o,const auto &d){
            record->observe(i,o,d,r.trace);
        });
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        std::unique_ptr<Record> rival;
        std::unique_ptr<ai::Learner> opponent;
        if(spar) {
            // Independent backend, recurrent state and counters. The opposing
            // bank is fixed before applying a training candidate's changes.
            rival=std::make_unique<Record>();
            auto other=std::make_unique<field::Frozen>(r.opponent,
                [&](const auto &i,const auto &o,const auto &d){rival->observe(i,o,d,false);});
            opponent=std::make_unique<ai::Learner>(profiles,std::filesystem::path{},
                std::move(other),field::frozen_options());
            opponent->mode(ai::Mode::Frozen);
        }
        World world(catalog,terrain,false,48,std::span<const PropPlacement>{props},false);
        // World creation assigns the high word of every handle. Assign it
        // in case order before stepping independent training simulations.
        if(r.ordered)r.ordered->opening.unlock();
        if(pvp)world.enable_battleground_stealth();
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_fast_forward(fast);world.set_relation(0,1,-1,true);world.enable_native_timing(profile);
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        if(spar) {
            World::FactionLearners controllers{};
            controllers[0]=&learner;controllers[1]=opponent.get();
            modes[1]=ai::Mode::Frozen;
            world.attach_combat_ai(controllers,modes);
        } else world.attach_combat_ai(&learner,modes);
        std::vector<Participant> pilots;
        std::array<double,2> damage{},peak{};
        std::array<unsigned,2> kills{},active{};
        std::array<std::set<std::uint64_t>,2> distinct;
        J events=J::array(),starts=J::array(),timeline=J::array();
        const auto add=[&](unsigned model,unsigned side,h3::Vec pos,double yaw,bool frozen=false) {
            const auto id=frozen?"core:ai_test_target":profiles.at(model).base;
            auto h=world.spawn(id,side,pos,yaw,frozen?ActorRole::Npc:ActorRole::Field);
            check(h && world.inspect(h),"Deployment failed");
            const auto &a=*world.inspect(h);
            starts.push_back({{"team",side},{"base",id},{"role",model},{"ref",h.ref},{"position",point(a.position)},
                {"yaw",a.yaw},{"health",a.values.health()}});
            pilots.push_back({model,side,h,a.position});
            const auto target=at(0,side?-axis*9.:axis*9.);
            if(frozen)check(world.set_ai(h,false),"Failed passive setup");
            else {
                const bool lua=side && !spar;
                check(world.set_tactical_order(h,target,52.,60.,false,
                    lua?TacticalOrder::Combat::Native:TacticalOrder::Combat::Adaptive,{},true),"Combat order failed");
                check(lua==world.externally_controlled(h) && lua!=world.learned_controls(h),
                      "Wrong combat controller at spawn");
            }
            return h;
        };
        const auto seconds=flags?48u:r.task.find("-long")!=std::string::npos?40u:defend?14u:duel?18u:control?26u:contest?36u:24u;
        MatchDefinition rules;
        std::unique_ptr<PackMatchSession> match;
        unsigned defended=0,interrupted=0,channels=0,assaulted=0,captured=0;
        const auto observe_event=[&](const auto &event) {
            events.push_back({{"tick",world.stats().ticks},{"kind",event.kind},{"team",event.team},{"site",event.objective}});
            if(event.team==0) {defended+=event.kind=="defended";captured+=event.kind=="captured";}
            if(event.team==1) {interrupted+=event.kind=="channel_interrupted";assaulted+=event.kind=="assaulted";}
        };
        const auto step=[&]{
            const auto before=match?match->notifications().size():0;
            world.step();
            if(match) {
                // Use notifications precede the match step. Record only
                // the new suffix before the match clears that buffer.
                for(const auto &event:match->notifications().subspan(before))observe_event(event);
                match->advance();
                for(const auto &event:match->notifications())observe_event(event);
            }
        };
        if(flags) {
            rules.id="field:flags";rules.name="Flag contest";rules.capabilities={"flag"};
            rules.control.teams=unsigned(catalog.factions.size());rules.control.sites=0;
            rules.control.limit=seconds*30+1;rules.control.cap=3;
            rules.control.intervals={30};rules.control.income={0};
            const double off=variation(6.);
            for(int i=0;i<2;++i) {
                const int owner=flip?1-i:i;
                const int dir=owner?1:-1;
                rules.objectives.push_back({.id=owner?"b":"a",.label=owner?"Blue":"Amber",
                    .kind=MatchObjectiveKind::Flag,.point={shift+dir*off,dir*axis*14.},
                    .radius=2.4,.owner=owner,.award=1,.return_ticks=450,.reset_ticks=240});
            }
            match=std::make_unique<PackMatchSession>(world,rules);
            match->advance();
        } else if(defend || control || contest) {
            rules.id="field:contest";rules.name="Control";rules.capabilities={"control"};
            rules.control.teams=static_cast<unsigned>(catalog.factions.size());rules.control.sites=defend?1:2;
            rules.control.channel=30;rules.control.claim=defend?240:120;rules.control.limit=seconds*30+120;rules.control.cap=2000;
            rules.control.intervals.assign(rules.control.sites+1,30);rules.control.income.assign(rules.control.sites+1,1);
            if(contest)rules.control.income[2]=2;
            rules.control.income[0]=0;
            const double site=defend?shift:-10.+shift;
            rules.objectives.push_back({.id="near",.label="Western post",.point={site,contest?0.:axis*4.},
                .radius=2.,.owner=kind=="split" || contest?-1:0});
            if(control || contest)rules.objectives.push_back({.id="far",.label="Eastern post",
                .point={10.+shift,contest?0.:axis*9.},.radius=2.,.owner=-1});
            match=std::make_unique<PackMatchSession>(world,rules);
            match->advance();
            if(defend || kind=="reinforce") {
                auto h=add(0,1,at(site,axis*4.),variation(.7),true);
                check(match->request_channel(h,0),"Opponent failed to start channel");++channels;
                if(kind!="defense")for(unsigned t=0;t<34;++t)step();
            }
            if(defend)add(role,0,at(shift+variation(1.2),-axis*(4+variation(.8))),variation(.6)+(flip?std::numbers::pi:0.));
        }
        if(squad || control || duel) {
            const double half=tight?4.+variation(1.6):focus?17.+variation(5.):
                              duel?7.5+variation(5.):11.+variation(3.);
            for(unsigned pass=0;pass<2;++pass) {
                const unsigned side=flip?1-pass:pass;
                if(control && side==1)continue;
                std::vector<unsigned> line(std::begin(field::roles),std::end(field::roles));
                std::shuffle(line.begin(),line.end(),random);
                if(trio)line.resize(3);
                const unsigned offset=r.task.find("-mix")!=std::string::npos?seed:(r.ordered?r.ordered->index:index);
                if(duel)line={side && kind=="cross"?field::roles[(offset+role)%std::size(field::roles)]:role};
                for(unsigned i=0;i<line.size();++i) {
                    const double east=shift+(double(i)-.5*(line.size()-1))*2.85+variation(.4);
                    const int direction=axis*(side?-1:1);
                    const double yaw=(direction<0?std::numbers::pi:0)+variation(1.2);
                    add(line[i],side,at(east,-direction*(half+variation(.5))),yaw);
                }
            }
        }
        J impacts=J::array();
        unsigned observed_tick=0;
        world.observe_actor_damage([&](const ActorDamage &hit) {
            if(film)impacts.push_back({observed_tick,hit.attacker,hit.victim.ref,hit.applied,hit.lethal});
            for(auto &victim:pilots)if(victim.handle==hit.victim) {
                victim.lost+=hit.applied;victim.dead|=hit.lethal;
                for(auto &a:pilots)if(a.handle.ref==hit.attacker && a.team!=victim.team) {
                    a.damage+=hit.applied;a.kills+=hit.lethal;damage[a.team]+=hit.applied;kills[a.team]+=hit.lethal;
                }
            }
        });
        const auto begin=world.stats().ticks;
        const auto start=std::chrono::steady_clock::now();
        unsigned first_damage=0,checks=0;
        for(unsigned tick=1;tick<=seconds*30;++tick) {
            observed_tick=tick;
            step();
            if(!first_damage && damage[0]>0)first_damage=tick;
            active.fill(0);
            const bool sample=film && (tick==1 || tick%3==0);
            J frame=J::array();
            for(auto &p:pilots) {
                const auto *a=world.inspect(p.handle);
                if(!a || !a->values.alive()){p.dead=true;continue;}
                ++active[p.team];
                p.travelled+=space.dist(p.previous,a->position);p.previous=a->position;
                peak[p.team]=std::max(peak[p.team],a->values.velocity);
                if(sample) {
                    J unit={p.handle.ref,point(a->position),a->values.health(),a->yaw,a->sneaking};
                    if(!p.team || spar) {
                        const auto &v=(p.team?rival:record)->last[p.role];
                        const auto *choice=(p.team?*opponent:learner).last_choice(p.handle.ref);
                        unit.push_back(v.count?int(v.plan):-1);
                        unit.push_back(v.skill);
                        unit.push_back(v.probe);
                        unit.push_back(choice && choice->autonomous ? choice->autonomous->focus_id : 0);
                    }
                    frame.push_back(std::move(unit));
                } else if(!film && r.trace && tick%6==0)
                    frame.push_back({p.handle.ref,point(a->position),a->values.health(),a->yaw});
                if(p.team && (duel || squad) && !spar) {
                    if(const auto bot=world.actor_control_report(p.handle)) {
                        p.script=bot->policy;
                        p.script_calls=bot->plans;p.failures=bot->failures;
                        check(!p.failures,"Scripted opponent failed");
                    }
                }
                if(p.team && !spar)continue;
                const auto &policy=p.team?*opponent:learner;
                if(const auto *c=policy.last_choice(p.handle.ref);c && c->tick==world.stats().ticks && c->autonomous) {
                    ++p.decisions;
                    const auto &action=*c->autonomous;
                    if(action.focus_id)p.focus.insert(action.focus_id);
                    if(action.goal_id) {
                        p.goals.insert(action.goal_id);
                        distinct[p.team].insert(action.goal_id);
                    }
                }
            }
            if(sample) {
                J arrows=J::array(),posts=J::array(),scores=J::array();
                for(const auto &arrow:world.projectiles())
                    arrows.push_back({arrow.faction,point(arrow.previous),point(arrow.position)});
                if(match) {
                    for(const auto &post:match->view().objectives)posts.push_back({post.owner,post.attacker});
                    const auto &values=match->view().scores;
                    scores={values.at(0),values.at(1)};
                }
                timeline.push_back({{"tick",tick},{"units",std::move(frame)},{"arrows",std::move(arrows)},
                                    {"posts",std::move(posts)},{"scores",std::move(scores)}});
            } else if(!frame.empty())timeline.push_back({{"tick",tick},{"units",std::move(frame)}});
            if((duel || squad) && !contest && (!active[0] || !active[1]))break;
            if(flags && match->complete())break;
        }
        const double wall_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        check(learner.settle() && !learner.training_updates() && !learner.stats().missed &&
            record->info.policy_count && world.errors().empty(),"Invalid team evaluation");
        J details=J::array();
        for(const auto &p:pilots) {
            if(p.team && (duel || squad) && !spar)check(p.script_calls && !p.script.empty(),"Inactive scripted opponent");
            if(const auto *a=world.inspect(p.handle))checks+=unsigned(a->combat_search.field_candidate_checks);
            details.push_back({{"ref",p.handle.ref},{"team",p.team},{"role",p.role},{"travelled",p.travelled},
                {"damage",p.damage},{"loss",p.lost},{"kills",p.kills},{"dead",p.dead},{"goals",p.goals},
                {"focus",p.focus},{"decisions",p.decisions},{"script",p.script},
                {"script_calls",p.script_calls},{"script_failures",p.failures}});
        }
        J owners=J::array(),attackers=J::array();
        bool held=true;
        if(match)for(const auto &o:match->view().objectives) {
            owners.push_back(o.owner);attackers.push_back(o.attacker);
            held=held && o.owner==0 && o.attacker<0;
        }
        double hp[2]{};
        for(const auto &p:pilots)if(const auto *a=world.inspect(p.handle);a && !p.dead)hp[p.team]+=a->values.health();
        const auto &stats=learner.stats();
        J report={{"seed",seed},{"split",r.split},{"start",starts},{"participants",details},{"kind",kind},
            {"fast_forward",fast},{"world_digest",std::to_string(world.digest())},{"ticks",world.stats().ticks-begin},
            {"wall_seconds",wall_seconds},{"peak_speed",peak},{"alive",active},{"hp",hp},{"damage",damage},{"kills",kills},
            {"first_damage",first_damage},{"healing",{world.factions()[0].healing,world.factions()[1].healing}},
            {"enemy_channels",channels},{"defended",defended},{"interrupted",interrupted},{"assaulted",assaulted},
            {"captured",captured},{"events",events},{"ownership",owners},{"attackers",attackers},{"goals",distinct[0]},
            {"use_requests",world.autonomous_objective_stats().use_requests},
            {"use_accepted",world.autonomous_objective_stats().uses_accepted},
            {"plans",record->plans},{"cadence",record->cadence()},{"pvp_stealth",pvp},{"signals",record->signals},
            {"accepted",record->accepted},{"requested",record->pressed},
            {"eligible",record->eligible},{"positive_eligible",record->positive},
            {"closest_reach_ratio",record->closest_ratio},{"in_reach_frames",record->attacks_in_reach},
            {"armed_frames",record->armed_contacts},
            {"information",record->info.json()},{"probe_requests",stats.sense_requests},
            {"sweep_requests",stats.field_sweeps},{"survivor_candidate_checks",checks},
            {"missed",stats.missed},{"updates",learner.training_updates()},{"cpu_inferences",stats.cpu_inferences},
            {"roster",std::to_string(learner.digest())},{"continuity",true},
            {"passed",match?held && (!defend || defended || interrupted):active[0]>0 && !active[1]}};
        if(match) {
            const auto &scores=match->view().scores;
            check(scores.size()>=2,"Missing score for either team");
            report["scores"]={scores[0],scores[1]};
            if(flags) {
                report["flag_rules"]=true;
                report["escort"]={{"observed",record->observed_flags},{"thief",record->seen_thief},
                    {"runner",record->seen_runner},{"carrying",record->carrying},
                    {"selected_thief",record->pursuing},{"near_runner",record->protecting}};
                for(unsigned t=0;t<2;++t) {
                    const auto deliveries=std::ranges::count_if(events,[&](const auto &e) {
                        return e["kind"]=="flag_delivery" && e["team"]==t;
                    });
                    check(deliveries==scores[t],"Unattributed flag score");
                }
            }
            if(contest) report["passed"]=scores[0]>scores[1];
        }
        if(spar) {
            check(opponent->settle() && !opponent->training_updates() && !opponent->stats().missed &&
                  rival->info.policy_count && !rival->info.unbound && !world.stats().lua_calls,
                  "Invalid neural opponent trajectory");
            report["opponent"]={{"roster",std::to_string(opponent->digest())},
                {"information",rival->info.json()},{"plans",rival->plans},{"goals",distinct[1]},
                {"requested",rival->pressed},{"accepted",rival->accepted},
                {"missed",opponent->stats().missed},{"updates",opponent->training_updates()}};
            for(auto model:field::roles)
                report["opponent"]["banks"][std::to_string(model)]=std::to_string(r.opponent[model]->digest);
        }
        if(squad || control) {
            if(!trio)report["lineup"]=field::roles;
            else for(const auto &p:pilots)report["trios"][std::to_string(p.team)].push_back(p.role);
            for(auto model:field::roles)report["banks"][std::to_string(model)]=std::to_string(r.banks[model]->digest);
        }
        if(profile)report["cpu"]=cpu(world.stats().cpu);
        if(r.trace || film)report["timeline"]=std::move(timeline);
        if(r.trace)report["trace"]=std::move(record->trace);
        if(film) {
            report["arena"]={{"radius",recipe.curvature_radius},{"site_shift",shift},
                             {"wall",wall},{"angle",slope},{"axis",axis}};
            report["impacts"]=std::move(impacts);
        }
        emit(r,role,std::move(report));learner.end_world();
        if(opponent)opponent->end_world();
    }
}
} // namespace curved::field_lab
