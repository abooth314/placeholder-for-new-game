#include "measurement.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <bit>
#include <numbers>
#include <random>
#include <set>

namespace curved::field_lab {
namespace {
J spawn_row(const Actor &a) {
    const auto p=a.position;
    return {a.base,a.faction,a.handle.ref,p.t,p.x,p.y,p.z,a.yaw,a.values.health()};
}
}
// The reserve actor does not exist before the second wave. Pilot and baseline
// get identical starts, timings and opponent coordinates. No cue can be
// inferred by inspecting the evaluator, its random sequence or a hidden row.
void crowd(const Run &r,unsigned role) {
    const auto mode=[&](std::string_view name){return r.task.find(name)!=std::string::npos;};
    const bool aid=mode("-aid"),open=mode("-open"),far=mode("-far"),behind=mode("-rear");
    const bool armed=mode("-armed");
    const bool masked=mode("-retain") || mode("-fixedscan") || mode("-wide");
    check(!aid || !armed,"An injured ally is not an attacker");
    static const auto catalog=[&] {
        auto content=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(content);return content;
    }();
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    for(unsigned k=0;k<r.count;++k) {
        const auto seed=(r.split<<30)|(r.seed+k);
        std::mt19937 random(seed);
        const auto roll=[&](double a,double b){return std::lerp(a,b,double(random())/std::mt19937::max());};
        MapRecipe recipe;recipe.id="field:crowd";recipe.name="Field attention";
        recipe.radius=82;recipe.curvature_radius=160;recipe.generate_scenery=false;recipe.relief=0;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        recipe.layout->grass_blades=false;
        for(unsigned t=0;t<catalog.factions.size();++t)recipe.layout->homes.push_back({(double(t)-2.)*7.,-63.});
        Terrain terrain(recipe,seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        // Different seeds vary the arrival over all four cooldown phases.
        // Keep an equal observation window for every staggered case.
        const bool stagger=mode("-stagger");
        const unsigned wave=stagger?37+random()%120:45+random()%11;
        const unsigned duration=stagger?wave+189:240;
        const double side=random()%2?1.:-1.;
        const double flank=(behind?std::numbers::pi:1.57)+roll(-.29,.29);
        const double depth=far?roll(34.,51.):roll(6.5,10.5);
        Handle arrival{};
        J start=J::array(),trace=J::array();
        unsigned samples=0,first=0,focus=0,target_probes=0,peak=0,filled=0,kept=0,eligible=0;
        unsigned offered=0,released=0,applied=0,at_wave=0,seen_frames=0,arrived=0;
        unsigned pre=0,post=0,prior_released=0,first_focus=0;
        double damage=0,received=0,healed=0,walked=0,moved=0;
        ai::AutonomousMemory memory{};
        std::uint64_t primary=0;
        auto backend=std::make_unique<Instrument>(r,[&](const auto &in,const auto &out,const auto &d){
            const auto &o=in.observation;const auto &s=o.self;
            check(in.model==role && in.memory==memory,"Unbound crowd observation or lost memory");
            memory=out.memory;++samples;
            unsigned count=0;bool newcomer=false,retained=false;
            const auto identity=[&](unsigned index) {
                return index<ai::autonomous_actor_rows?o.typed.objects[index].identity:std::uint64_t{};
            };
            for(unsigned i=0;i<ai::autonomous_actor_rows;++i) {
                const auto &a=o.objects[i];
                if(!a[ai::AutoPresent])continue;
                const bool side_match=aid?a[ai::AutoRelation]>0:a[ai::AutoRelation]<0;
                if(!side_match)continue;
                ++count;
                newcomer|=arrival && identity(i)==arrival.ref && a[ai::AutoVisible]>0;
                retained|=primary && identity(i)==primary;
                if(d.attention.release_rows&(1U<<i)) {
                    check(i!=d.queried && i!=d.focus && i!=d.skill_target && !o.typed.objects[i].current_focus,
                          "Policy discarded a protected row");
                    prior_released+=arrival && primary && identity(i)==primary;
                }
            }
            check(count<=ai::contacts_per_side,"Overflowed a relationship group");
            peak=std::max(peak,count);
            if(!arrival) {
                pre=count;
                if(identity(d.focus))primary=identity(d.focus);
            } else {
                ++post;kept+=retained;seen_frames+=newcomer;
                if(newcomer && !first)first=samples;
                if(identity(d.focus)==arrival.ref) {
                    if(!first_focus)first_focus=samples;
                    ++focus;
                }
                target_probes+=identity(d.queried)==arrival.ref;
            }
            if(s[field::SearchReady]>0) {
                ++eligible;filled+=count==ai::contacts_per_side;
                offered+=std::popcount(d.attention.release_rows);
                if(r.trace)trace.push_back({{"tick",unsigned((samples-1)*ai::decision_ticks+1)},
                    {"decision",samples},{"focus",identity(d.focus)},{"count",count},{"visible",newcomer},
                    {"candidate_rows",d.attention.release_rows},{"bids",d.eviction_scores},
                    {"coarse",unsigned(d.sweep)},{"attention",d.attention_input},{"change",d.attention.adjustment},
                    {"orientation",d.orientation},{"bearing_scores",d.bearings}});
            }
        });
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,36,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;world.set_fast_forward(true);
        world.set_relation(0,1,-1,true);
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&learner,modes);
        const auto pilot=world.spawn(profiles.at(role).base,0,at(0,0),0.,ActorRole::Field);
        check(pilot && world.set_tactical_order(pilot,at(0,24),65.,70.,false,
            TacticalOrder::Combat::Adaptive,{},true) && world.learned_controls(pilot),"Missing pilot");
        start.push_back(spawn_row(*world.inspect(pilot)));
        const auto add=[&](double x,double z,bool late) {
            const auto pos=at(x,z);
            const bool attack=late && armed;
            const auto h=world.spawn(attack?"core:archer":"core:ai_test_target",aid?0:1,pos,
                std::atan2(-x,-z),attack?ActorRole::Field:ActorRole::Npc);
            check(h && world.teleport(h,pos),"Invalid crowd placement");
            if(attack)check(world.set_tactical_order(h,at(0,0),65.,70.,false,
                TacticalOrder::Combat::Native,{},true) && world.externally_controlled(h),"Missing attacking script");
            else check(world.set_ai(h,false),"Cannot hold passive contact");
            if(aid && late)check(world.set_actor_value(h,Value::MaxHealth,120.) &&
                world.set_actor_value(h,Value::HealthCurrent,29.),"Failed to injure patient");
            start.push_back(spawn_row(*world.inspect(h)));
            return h;
        };
        for(unsigned i=0;i<ai::contacts_per_side-unsigned(open);++i) {
            const double theta=(double(i)-4.5)*.22+roll(-.028,.028);
            const double range=(i%2?13.5:10.5)+roll(-.55,.55);
            add(range*std::sin(theta),range*std::cos(theta),false);
        }
        world.observe_actor_damage([&](const ActorDamage &e){
            if(e.attacker==arrival.ref && e.victim==pilot)received+=e.applied;
            if(e.attacker==pilot.ref && e.victim==arrival)damage+=e.applied;
        });
        auto last=world.inspect(pilot)->position;
        h3::Vec previous{};unsigned possible=0;
        for(unsigned tick=1;tick<=duration;++tick) {
            if(tick==wave) {
                at_wave=pre;
                arrival=add(side*depth*std::sin(flank),depth*std::cos(flank),true);
                previous=world.inspect(arrival)->position;
                arrived=samples;
            }
            world.step();
            const auto *actor=world.inspect(pilot);
            if(!actor)break;
            walked+=space.dist(last,actor->position);last=actor->position;
            const auto &search=actor->combat_search;
            if(search.field_requests!=applied) {
                check(search.field_requests==applied+1,"Lost a sweep");
                ++applied;
                const auto &v=search.requested;
                if(r.trace)trace.push_back({{"request_tick",tick},{"angle",std::arg(v.direction)},
                    {"inner",v.min_radius},{"outer",v.max_radius},{"near_half",v.near_half_width},
                    {"far_half",v.far_half_width},{"height",{v.min_height,v.max_height}},
                    {"high",v.highest_first},{"far",v.farthest_first},{"released",search.field_released}});
            }
            released=unsigned(search.field_released);
            if(arrival)if(const auto *a=world.inspect(arrival)) {
                moved+=space.dist(previous,a->position);previous=a->position;
                possible+=world.sees_actor(*actor,*a);
                if(aid)healed=std::max(healed,a->values.health()-29.);
            }
        }
        check(learner.settle() && !learner.training_updates() && !learner.stats().missed &&
              samples && arrived && !world.errors().size(),"Invalid closed-loop attention test");
        const auto &stats=world.stats();
        const bool dead=!world.inspect(pilot);
        check(stats.field_sweeps>=applied && stats.field_sweeps-applied<=unsigned(dead) &&
              stats.field_openings>=released && stats.field_openings-released<=unsigned(dead),
              "Unaccounted search on a live pilot");
        check(stats.field_openings+stats.field_stale_releases==learner.stats().field_release_requests &&
              (!masked || !learner.stats().field_release_requests),"Unaccounted release at native boundary");
        J report={{"seed",seed},{"start",start},{"task","crowd"},{"wave",wave},{"side",side},{"depth",depth},
            {"role",role},{"interval",ai::decision_ticks},{"decisions",samples},{"post",post},{"peak",peak},
            {"full_when_arrived",at_wave==ai::contacts_per_side},{"occupied",at_wave},{"possible_ticks",possible},
            {"guided",armed},{"healer",aid},{"reserve_motion",moved},{"pilot_motion",walked},
            {"prior",primary},{"retained_frames",kept},{"prior_released",prior_released},
            {"eligible",eligible},{"saturated",filled},{"predicted_releases",offered},
            {"opened",stats.field_openings},{"native_sweeps",stats.field_sweeps},{"sector_cost_proxy",stats.field_sector_cost},
            {"stale",stats.field_stale_releases},{"issued",learner.stats().field_release_requests},
            {"dead",dead},{"last_live_openings",released},{"last_live_sweeps",applied},
            {"observed",first>0},{"new_appearances",seen_frames},{"new_focus",focus},{"new_probes",target_probes},
            {"notice_delay_decisions",first?int(first-arrived):-1},{"focus_delay_decisions",first_focus?int(first_focus-arrived):-1},
            {"dealt",damage},{"received",received},{"healed",healed},{"continuity",true},
            {"roster",std::to_string(learner.digest())},{"updates",learner.training_updates()},{"missed",learner.stats().missed}};
        if(r.trace)report["trace"]=std::move(trace);
        emit(r,role,std::move(report));
    }
}
} // namespace curved::field_lab
