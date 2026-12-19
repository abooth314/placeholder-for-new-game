#include "measurement.hpp"
#include "ai/typed_io.hpp"
#include "modes/pack_match.hpp"
#include "sim/autonomous_objectives.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <numbers>
#include <random>

namespace curved::field_lab {
namespace {
J point(h3::Vec v) {return {v.t,v.x,v.y,v.z};}
}
// Native PackMatchSession owns eligibility, pickup, carrying, release and
// scoring. There is no waypoint, movement order, score or event input here.
void relay(const Run &r,unsigned role) {
    const bool barrier=r.task.starts_with("relay-wall");
    const bool recover=r.task.starts_with("relay-return");
    check(barrier || recover || r.task.starts_with("relay-run"),"Unknown flag exercise");
    constexpr auto cover="field:flag-cover";
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    static const auto catalog=[&]{
        auto c=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(c);
        c.visuals.emplace(cover,VisualRecipe{cover,{{.primitive=Primitive::Box,
            .center={0,1.7f,0},.size={10,3.4f,1},.solid=true}}});
        return c;
    }();
    for(unsigned k=0;k<r.count;++k) {
        const auto seed=(r.split<<30)|(r.seed+k);
        std::mt19937 rng(seed);
        const auto roll=[&](double a,double b){return a+(b-a)*rng()/double(std::mt19937::max());};
        const double sign=(rng()%2)?1.:-1.,length=barrier?roll(18,24):roll(10,14);
        const double east=roll(-3,3),slope=roll(-.29,.29);
        const auto base=profiles.at(role).base;
        MapRecipe m;m.id="field:relay";m.name="Flag run";m.radius=58;m.curvature_radius=128;m.relief=0;
        m.generate_scenery=false;
        m.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        m.layout->grass_blades=false;
        for(unsigned i=0;i<catalog.factions.size();++i)m.layout->homes.push_back({double(i)*5.-10.,-38.});
        Terrain terrain(m,seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        std::vector<PropPlacement> walls;
        if(barrier)walls.push_back({cover,"Wall",at(0,0),slope,1.,-1,true});
        MatchDefinition rules;
        rules.id="field:relay";rules.name="Flag run";rules.capabilities={"flag"};
        rules.control.teams=unsigned(catalog.factions.size());rules.control.sites=0;
        rules.control.cap=3;rules.control.limit=1500;
        rules.control.income={0};rules.control.intervals={30};
        const unsigned first=rng()%2;
        for(unsigned i=0;i<2;++i) {
            const int owner=int(first^i);
            const double direction=owner?1.:-1.;
            rules.objectives.push_back({.id=owner?"away":"home",.label=owner?"Far flag":"Home flag",
                .kind=MatchObjectiveKind::Flag,.point={direction*east,direction*sign*length},
                .radius=2.,.owner=owner,.award=1,.return_ticks=1800,.reset_ticks=240});
        }
        const auto home=at(-east,-sign*length),away=at(east,sign*length);
        auto last=ai::AutonomousMemory{};
        Information info;
        unsigned carrying=0,route=0,detours=0,follow=0,mount=0,bearings=0;
        unsigned homebound=0,attempted_drop=0;
        J trace=J::array(),events=J::array();
        auto backend=std::make_unique<Instrument>(r,[&](const ai::AutonomousInput &in,
                   const ai::AutonomousOutput &out,const field::Decision &d) {
            check(in.model==role && in.memory==last,"Broken flag pilot identity or state");
            last=out.memory;
            const auto &o=in.observation;
            info.read(o,d);
            const bool cargo=o.self[ai::AutoContextBegin+5]>0;
            const auto goal=d.goal;
            const bool selected=goal>=ai::autonomous_actor_rows && goal<ai::autonomous_objects;
            const bool ours=selected && o.objects[goal][ai::AutoRelation]>0;
            const bool flag=selected && o.objects[goal][ai::AutoStateBegin+unsigned(AutonomousKind::Flag)]>0;
            const auto pressed=[&](unsigned b){return out.request_logits[b]>0 && (ai::typed_request_mask(o)&(1U<<b));};
            carrying+=cargo;
            homebound+=cargo && ours;
            bearings+=selected;
            attempted_drop+=cargo && flag && !ours && pressed(ai::AutoUse);
            route+=o.self[field::RouteLength]>0;
            detours+=o.self[field::Detour]>0;
            follow+=pressed(ai::AutoFollowRoute);
            mount+=pressed(ai::AutoMount);
            if(r.trace) {
                J rows=J::array();
                for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
                    const auto &a=o.objects[i];
                    if(!a[ai::AutoPresent])continue;
                    rows.push_back({i,a[ai::AutoRelation],a[ai::AutoDistance],
                        a[ai::AutoStateBegin+unsigned(AutonomousKind::Flag)],a[ai::typed_scene_state+1],
                        a[ai::typed_scene_state+3],a[ai::typed_scene_state+4],a[ai::AutoUseEligible],out.goal_logits[i]});
                }
                trace.push_back({{"i",info.policy_count},{"goal",goal},{"plan",d.plan},{"cargo",cargo},
                    {"rows",std::move(rows)},{"focus",d.focus},{"travel",d.traveling},{"probe",unsigned(d.probe)},
                    {"use",pressed(ai::AutoUse)},{"route",pressed(ai::AutoFollowRoute)},{"mount",pressed(ai::AutoMount)},
                    {"last_accepted",o.typed.self.accepted},{"modes",d.modes},
                    {"relay",d.relay},{"bids",d.relay_bids}});
            }
        });
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,12,walls,false);
        world.reinforce_rate=0;world.ai=world.combat=true;
        world.set_relation(0,1,-1,true);
        world.set_fast_forward(true);
        const auto lift=[&](h3::Vec pos){return space.offset(pos,0,1.35,0);};
        const bool blocked=!world.visible_at(lift(home),lift(away));
        check(blocked==barrier,"Flag lane did not reproduce its expected sight line");
        // Measure the two physical crossings in the wall's tangent frame.
        // This is diagnostic only. It cannot route or push an actor.
        const auto center=at(0,0);
        const auto frame=space.frame(center,slope);
        const auto local=[&](h3::Vec p){
            const auto v=space.log(center,p);
            return std::array{space.dot(v,frame.east),space.dot(v,frame.north)};
        };
        unsigned outbound=0,inbound=0;
        double lateral=1.e10;
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&learner,modes);
        PackMatchSession match(world,rules);
        match.advance();
        if(recover) {
            // A prior carrier dropped the pilot's own flag. Its automatic
            // return is later than the timeout. No pilot action is scripted.
            auto thief=world.spawn("core:ai_test_target",1,home,0.,ActorRole::Npc);
            check(thief && match.interact(thief) && match.interact(thief) && world.kill(thief),
                  "Failed to set up a real dropped flag");
        }
        const auto origin=at(-east+roll(-1,1),sign*(-length+(recover?5.5:1.3)));
        const auto yaw=roll(-std::numbers::pi,std::numbers::pi);
        auto pilot=world.spawn(base,0,origin,yaw,ActorRole::Field);
        check(pilot && world.learned_controls(pilot),"Relay did not receive a Field pilot");
        auto prior=world.inspect(pilot)->position;
        const J starts={{"ref",pilot.ref},{"base",base},{"position",point(prior)},{"yaw",world.inspect(pilot)->yaw},
            {"home",point(home)},{"away",point(away)},{"first",first},{"dropped",recover},
            {"barrier",barrier},{"slope",slope}};
        unsigned take=0,deliver=0,drops=0,returned=0;
        double path=0,loaded=0,nearest=space.dist(prior,away),gap=space.dist(home,away);
        bool held=false;
        const auto record=[&](const auto &e){
            if(e.team!=0 || !e.kind.starts_with("flag_"))return;
            const auto tick=unsigned(world.stats().ticks);
            events.push_back({tick,e.kind,e.objective,e.amount});
            if(e.kind=="flag_take"){if(!take)take=tick;held=true;}
            if(e.kind=="flag_drop"){++drops;held=false;}
            if(e.kind=="flag_return")returned=tick;
            if(e.kind=="flag_delivery"){deliver=tick;held=false;}
        };
        constexpr unsigned duration=36*30;
        for(unsigned t=1;t<=duration && !deliver;++t) {
            const auto count=match.notifications().size();
            world.step();
            // An accepted Use runs inside the world step. The subsequent
            // match step clears the event buffer and emits scoring events.
            for(const auto &e:match.notifications().subspan(count))record(e);
            auto *a=world.inspect(pilot);
            check(a && a->values.alive(),"Lost the flag exerciser");
            const auto moved=space.dist(prior,a->position);
            if(barrier) {
                const auto [x0,z0]=local(prior);
                const auto [x1,z1]=local(a->position);
                if((z0<0)!=(z1<0)) {
                    lateral=std::min(lateral,std::abs(std::lerp(x0,x1,-z0/(z1-z0))));
                    if(held)++inbound;
                    else ++outbound;
                }
            }
            path+=moved;prior=a->position;
            if(held){loaded+=moved;gap=std::min(gap,space.dist(prior,home));}
            nearest=std::min(nearest,space.dist(prior,away));
            match.advance();
            for(const auto &e:match.notifications())record(e);
        }
        const auto &stats=learner.stats();
        const auto &objectives=world.autonomous_objective_stats();
        check(learner.settle() && !stats.missed && !learner.training_updates() && !info.unbound &&
              world.errors().empty() && info.policy_count && match.script_error().empty(),"Invalid flag run");
        const auto points=match.view().scores.at(0);
        check((deliver!=0)==(points==1) && (!deliver || (take && loaded>1 && carrying)),
              "Delivery without physical return or score");
        check(!barrier || !deliver || (outbound && inbound && lateral>4.95),
              "Wall delivery lacked two physical passages around the barrier");
        J reasons=J::array();
        if(!take)reasons.push_back("missed pickup");
        if(recover && !returned)reasons.push_back("missed friendly return");
        if(!deliver)reasons.push_back("no point scored");
        if(drops)reasons.push_back("dropped while carrying");
        J row={{"seed",seed},{"task","relay"},{"start",starts},{"take",take},{"returned",returned},
            {"delivered",deliver},{"dropped",drops},{"score_points",points},{"events",events},
            {"travelled",path},{"loaded_metres",loaded},{"closest_away",nearest},{"closest_home_loaded",gap},
            {"blocked",blocked},{"outbound",outbound},{"inbound",inbound},
            {"min_lateral",outbound || inbound?J(lateral):J(nullptr)},
            {"carrying",carrying},{"home_goals",homebound},{"goals",bearings},{"drop_requests",attempted_drop},
            {"route_frames",route},{"detour_frames",detours},{"follow",follow},{"mount",mount},
            {"use_requests",objectives.use_requests},{"use_accepted",objectives.uses_accepted},
            {"information",info.json()},{"probe_requests",stats.sense_requests},{"sweep_requests",stats.field_sweeps},
            {"updates",learner.training_updates()},{"missed",stats.missed},{"teacher",false},{"continuity",true},
            {"ticks",world.stats().ticks},{"world_digest",std::to_string(world.digest())},
            {"passed",reasons.empty()},{"failure_reasons",reasons}};
        if(r.trace)row["trace"]=std::move(trace);
        emit(r,role,std::move(row));
        learner.end_world();
    }
}
} // namespace curved::field_lab
