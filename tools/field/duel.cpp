#include "lab.hpp"
#include "measurement.hpp"
#include "ai/typed_io.hpp"
#include "typed_activation_native_config.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <chrono>

namespace curved::field_lab {
namespace {
J position(const World &world,Handle handle) {
    const auto *a=world.inspect(handle);
    if(!a) return nullptr;
    return J{{"position",{a->position.t,a->position.x,a->position.y,a->position.z}},{"yaw",a->yaw},
             {"pitch",a->facing_pitch},{"hp",a->values.health()},{"ref",a->handle.ref}};
}
using SearchShape=std::array<double,10>;
SearchShape shape(const ai::SearchVolume &v) {
    return {v.min_radius,v.max_radius,v.near_half_width,v.far_half_width,v.direction.real(),v.direction.imag(),
        v.min_height,v.max_height,double(v.farthest_first),double(v.highest_first)};
}
struct Observation {
    std::vector<unsigned> presets;
    std::vector<SearchShape> proposed;
    Information information;
    J initial_trainee,initial_target,initial_patient;
    std::uint64_t entry_tick=0,first_decision=0,last_decision=0;
    void enter(const World &world,const CombatDrill::Lane &lane) {
        if(!initial_trainee.is_null())return;
        initial_trainee=position(world,lane.trainee);
        initial_target=position(world,lane.target);
        initial_patient=position(world,lane.ally.actor);
        entry_tick=world.stats().ticks;
    }
    void decision_tick(const World &world,const CombatDrill::Lane &lane) {
        const auto tick=world.stats().ticks;
        check((tick+static_cast<std::uint32_t>(lane.trainee.ref))%ai::decision_ticks==0 &&
              (!decisions || tick==last_decision+ai::decision_ticks),"Ability pilot skipped a live decision");
        if(!decisions)first_decision=tick;
        last_decision=tick;
    }
    void trace_geometry(const World &world,const CombatDrill::Lane &lane) {
        // Test instrumentation only, after inference. Never reaches a pilot.
        auto &row=rows.back();
        row["tick"]=world.stats().ticks;
        const auto *target=world.inspect(lane.target);
        const auto *actor=world.inspect(lane.trainee);
        if(!actor || !target)return;
        const auto &space=world.terrain().space();
        row["distance"]=space.dist(actor->position,target->position);
        row["target_hp"]=target->values.health();
        row["caster_hp"]=actor->values.health();
        row["target_speed"]=target->values.effective(Value::MoveSpeed);
        row["manual"]=target->manual_intent;
        row["scripted"]=world.externally_controlled(lane.target);
        row["moving"]=target->moving;
        row["remaining"]=target->moving?space.dist(target->position,target->move_goal):0.;
        for(const auto &r:world.runes())if(r.caster==actor->handle.ref) {
            row["ground_gap"]=space.dist(space.ground(r.site.position),space.ground(target->position));
            if(target->moving)
                row["move_gap"]=space.dist(space.ground(r.site.position),space.ground(target->move_goal));
            if(target->tactical_order)
                row["order_gap"]=space.dist(space.ground(r.site.position),space.ground(target->tactical_order->destination));
            row["arm_in"]=r.arms_at-world.time();
            row["caster_range"]=space.dist(actor->position,r.site.position);
        }
    }
    ai::AutonomousMemory previous{};
    std::array<unsigned,ai::typed_requests> eligible{},requested{},admitted{};
    std::array<unsigned,ai::autonomous_objects+1> slots{};
    std::array<unsigned,4> scans{};
    std::array<unsigned,3> plans{};
    unsigned decisions=0,visible=0,primary=0,first_seen=~0U,queries=0;
    double footprint=0;
    J rows=J::array();
    void read(const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const field::Decision &dec,
              Handle target,bool detail) {
        const auto &o=in.observation;
        information.read(o,dec);
        check(in.memory==previous,"Broken real pilot state continuity");
        previous=out.memory;
        ++slots[dec.focus];++plans[dec.plan];
        auto mask=ai::typed_request_mask(o);
        if(dec.sweep!=field::Sweep::None) {
            ++scans.at(unsigned(dec.sweep));++queries;
            const auto volume=ai::decode_search_controls(ai::encode_search_volume(field::volume(dec.sweep,dec.attention)));
            proposed.push_back(shape(volume));presets.push_back(unsigned(dec.sweep));
            footprint+=std::pow(volume.max_radius/160.,2);
        }
        for(unsigned i=0;i<ai::typed_requests;++i) {
            const auto bit=1U<<i;
            eligible[i]+=bool(mask&bit);
            requested[i]+=bool(mask&bit) && out.request_logits[i]>0;
            admitted[i]+=bool(o.typed.self.accepted&bit);
        }
        unsigned slot=ai::autonomous_none;
        for(unsigned i=0;i<ai::autonomous_actor_rows;++i)
            if(o.typed.objects[i].identity==target.ref && o.objects[i][ai::AutoPresent]>0 &&
               o.objects[i][ai::AutoVisible]>0) slot=i;
        if(slot<ai::autonomous_none) {
            ++visible;first_seen=std::min(first_seen,decisions);
            primary+=slot==dec.focus;
        }
        if(detail) {
            J selected=nullptr;
            if(dec.focus<ai::autonomous_none) {
                auto &r=o.objects[dec.focus];
                selected=J::array({r[ai::AutoForward],r[ai::AutoRight],r[ai::AutoUp],r[ai::AutoObjectVelocityForward],
                                  r[ai::AutoObjectVelocityRight],r[ai::AutoObjectVelocityUp],r[ai::AutoRelation],r[ai::AutoHealthFraction]});
            }
            rows.push_back({{"step",decisions},{"slot",slot},{"focus",dec.focus},{"selected",selected},
                {"probe",unsigned(dec.probe)},{"probe_features",dec.probing},
                {"reply",{o.self[field::ReplyStatus],o.self[field::ReplySlot],o.self[field::TerrainKind],o.self[field::TerrainStatus]}},
                {"tracking",dec.tracking},{"fighting",dec.fighting},{"plan",dec.plan},{"scan",unsigned(dec.sweep)},
                {"skill",dec.skill},{"skill_target",dec.skill_target},{"skill_input",dec.skill_input},
                {"considered",dec.considered},{"candidate",dec.candidate},
                {"rune",{o.self[field::HasRune],o.self[field::RuneArmed],o.self[field::RuneForward],
                         o.self[field::RuneRight],o.self[field::RuneUp]}},
                {"camouflage",o.self[field::CamouflageRemaining]},
                {"skill_output",dec.skill_output},{"planning",dec.planning},{"travel",dec.traveling},
                {"radius",o.self[field::Radius]},{"pitch",o.self[ai::AutoPitch]},{"draw",o.self[ai::AutoDraw]},
                {"look",{out.heads[0].real(),out.heads[0].imag()}},{"move",{out.heads[1].real(),out.heads[1].imag()}},
                {"logits",out.request_logits},{"mask",mask},{"last",o.typed.self.requested},{"receipt",o.typed.self.accepted}});
        }
        ++decisions;
    }
};
// The step that publishes a completed round can already run the new pilot.
// Snapshot probes and the world at tick 240, then attach any boundary-step
// observation to its own pilot before reading the previous round's counters.
void ability_cycle(const Run &run,unsigned role,unsigned seed,World &world,ai::Learner &bridge,
                   std::vector<Observation> &rotations) {
    using namespace std::chrono;
    const CombatDrill *drill=world.combat_drill();
    auto before=bridge.stats().sense_requests;
    for(unsigned turn=1;turn<=3;++turn) {
        auto &obs=rotations.at(turn-1);
        const auto &lane=drill->lanes().front();
        check(drill->round()==turn && lane.ability.definition && !drill->demonstrating(),"Missing ability exercise");
        const auto target=lane.target,trainee=lane.trainee;
        check(world.inspect(target) && world.inspect(trainee),"Missing ability participants");
        obs.enter(world,lane);
        auto prev=world.inspect(target)->position;
        double travel=0;
        const auto began=steady_clock::now();
        const auto life=trainee.ref;
        std::uint64_t died=0;
        while(world.stats().ticks<turn*240) {
            world.step();
            check(drill->round()==turn,"Early round boundary");
            if(const auto *p=world.inspect(trainee);!died && (!p || !p->values.alive()))
                died=world.stats().ticks;
            if(const auto *a=world.inspect(target)) {
                travel+=world.terrain().space().dist(prev,a->position);prev=a->position;
            }
        }
        check(bridge.settle(),"Unsettled round");
        const auto digest=world.digest();
        const auto after=bridge.stats().sense_requests;
        auto requests=after;
        for(unsigned i=0;i<requests.size();++i)requests[i]-=before[i];
        before=after;
        world.step();
        check(bridge.settle() && drill->round()==turn+1 && drill->last_completed_round() && obs.decisions && !bridge.stats().missed &&
              !bridge.training_updates() && world.errors().empty(),"Invalid ability cycle");
        const auto &finished=*drill->last_completed_round();
        const auto &result=finished.lanes.at(0);
        const auto &a=result.ability_after,&b=result.ability_before;
        check(finished.round==turn && finished.end_tick-finished.start_tick==240 &&
              !result.ability.empty() && !finished.demonstration && drill->lanes().front().trainee.ref!=life,
              "Wrong ability rotation, pilot lifetime, or teacher state");
        const auto through=died?died:finished.end_tick;
        check(obs.first_decision>finished.start_tick && obs.first_decision<=finished.start_tick+ai::decision_ticks &&
              obs.last_decision<=through && obs.last_decision+ai::decision_ticks>=through+(died?0:1) &&
              obs.last_decision-obs.first_decision==(obs.decisions-1)*ai::decision_ticks,
              "Ability decision coverage disagrees with the observed lifetime");
        J report={{"seed",seed},{"task","abilities"},{"round",turn},{"life",life},{"ability",result.ability},
            {"start_after_ticks",obs.entry_tick-finished.start_tick},
            {"death_tick",died?died-finished.start_tick:0},
            {"first_decision",obs.first_decision-finished.start_tick},{"last_decision",obs.last_decision-finished.start_tick},
            {"start",obs.initial_trainee},{"target_start",obs.initial_target},{"patient_start",obs.initial_patient},
            {"target_metres",travel},
            {"opportunities",a.opportunities-b.opportunities},{"choices",a.choices-b.choices},
            {"casts",a.casts-b.casts},{"outcomes",a.outcomes-b.outcomes},
            {"eligible",obs.eligible},{"requested",obs.requested},{"admitted",obs.admitted},
            {"information",obs.information.json()},{"probe_requests",requests},
            {"ticks",finished.end_tick-finished.start_tick},{"decisions",obs.decisions},{"continuity",true},
            {"roster",std::to_string(bridge.digest())},{"missed",bridge.stats().missed},
            {"teacher",false},{"updates",bridge.training_updates()},
            {"world_digest",std::to_string(digest)},{"seconds",duration<double>(steady_clock::now()-began).count()}};
        if(run.trace)report["trace"]=std::move(obs.rows);
        emit(run,role,std::move(report));
    }
}
}
void drill(const Run &run,unsigned role) {
    static const auto catalog=[&] {
        auto content=load_catalog(run.root/"assets",{},run.root/"assets/testingroom");
        author_combat_drill(content);
        return content;
    }();
    static const auto profiles=ai::load_profiles(run.root/"assets/core/combat_ai.lua");
    const bool broad=run.task.find("-broad")!=std::string::npos;
    const auto scenario=run.task.substr(0,run.task.find('-'));
    const bool live=scenario=="live",skills=scenario=="abilities",mixed=scenario=="mixed";
    const auto setup=activation_lab_native::scenario_configuration((live||skills||mixed)?"contacts":scenario);
    for(unsigned index=0;index<run.count;++index) {
        const auto start=std::chrono::steady_clock::now();
        CombatDrillOptions options;options.classes={profiles.at(role).base};options.copies=1;
        options.seed=(run.split<<30) | (run.seed+index);
        options.setup=mixed?DrillSetup::Mixed:DrillSetup::Level;
        options.targets=setup.moving?DrillTargets::Moving:DrillTargets::Stationary;
        options.distractions=live?DrillDistractions::LiveFire:skills?DrillDistractions::ClassAbilities:
            setup.contacts?DrillDistractions::Contacts:DrillDistractions::Off;
        options.shaped=false;options.lesson_levels={mixed?4u:setup.lesson_level};options.supervised_demonstration=false;
        if(skills)options.lesson_levels.clear();
        auto recipe=combat_drill_recipe(catalog.factions.size(),options);recipe.generate_scenery=false;
        Terrain terrain(recipe,options.seed,128,49);
        Observation obs;Handle target{},trainee{};
        const bool cycle=skills && run.task.find("-cycle")!=std::string::npos;
        std::vector<Observation> rotations(cycle?4:0);
        const World *active=nullptr;
        auto backend=std::make_unique<Instrument>(run,[&](const auto &input,const auto &out,const auto &decision){
            check(input.model==role,"Unexpected pilot in field drill");
            if(cycle) {
                check(active && active->combat_drill() && active->combat_drill()->round(),"Missing active rotation");
                const auto &lane=active->combat_drill()->lanes().front();
                auto &record=rotations.at(active->combat_drill()->round()-1);
                // A policy may turn the head on the reset tick itself. Save
                // the unmodified pose before that first command is applied.
                record.enter(*active,lane);
                record.decision_tick(*active,lane);
                record.read(input,out,decision,lane.target,run.trace);
                if(run.trace)record.trace_geometry(*active,lane);
            } else obs.read(input,out,decision,target,run.trace);
        });
        ai::Learner bridge(profiles,{},std::move(backend),field::frozen_options());
        bridge.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,48,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;world.set_relation(0,1,-1,true);
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&bridge,modes);world.start_combat_drill(options);
        world.set_fast_forward(run.task.find("-paced")==std::string::npos);
        world.enable_native_timing(run.task.find("-profile")!=std::string::npos);
        if(cycle) {
            active=&world;
            ability_cycle(run,role,options.seed,world,bridge,rotations);
            bridge.end_world();
            continue;
        }
        const auto &initial=world.combat_drill()->lanes().front();
        trainee=initial.trainee;target=initial.target;
        const auto other=initial.other_enemy.actor,ally=initial.ally.actor;
        check(world.inspect(trainee)&&world.inspect(target),"Missing native lane actors");
        if(setup.freeze_target)
            check(world.add_modifier(target,{"lab:stationary-target",Value::MoveSpeed,0,0}),"Could not freeze distractor control");
        if(broad) {
            world.attach_combat_ai(nullptr);bridge.end_world();world.ai=false;
            const auto *actor=world.inspect(trainee);check(actor && world.possess(trainee),"Broad pose admission failed");
            PlayerIntent cmd;cmd.facing=true;cmd.facing_yaw=actor->yaw+(index%4<2?-.55:.55);
            cmd.facing_pitch=index%2?-.55:.55;
            for(unsigned i=0;i<18;++i) {world.player_intent(cmd);world.step();}
            actor=world.inspect(trainee);
            check(actor && std::abs(std::remainder(actor->yaw-cmd.facing_yaw,2*std::acos(-1.)))<1.e-5 &&
                std::abs(actor->facing_pitch-cmd.facing_pitch)<1.e-5,"Corrective starting pose differs");
            world.release();world.ai=true;world.attach_combat_ai(&bridge,modes);
        }
        const auto begin=world.stats().ticks;
        const auto unit_start=position(world,trainee),target_start=position(world,target),
            other_start=position(world,other),ally_start=position(world,ally);
        auto prior=world.inspect(target)->position;
        auto self=world.inspect(trainee)->position;
        double path=0,walk=0,incoming=0,damage=0,other_damage=0,unclassified=0,peak=0;
        unsigned moving=0,kills=0,first_damage=0,checks=0,sweeps=0;
        std::array<unsigned,field::sweep_count> confirmed{};
        unsigned adjusted=0;
        std::vector<SearchShape> executed;
        double footprint=0;
        bool dead=false;
        world.observe_actor_damage([&](const ActorDamage &event){
            if(event.victim==trainee)incoming+=event.applied;
            if(event.attacker!=trainee.ref)return;
            if(event.victim==target) damage+=event.applied;
            else if(other && event.victim==other)other_damage+=event.applied;
            else {unclassified+=event.applied;return;}
            kills+=event.lethal;
            if(!first_damage)first_damage=unsigned(world.stats().ticks-begin);
        });
        const auto started=std::chrono::steady_clock::now();
        while(world.stats().ticks<240) {
            check(!world.combat_drill()->demonstrating(),"Teacher entered frozen trial");
            world.step();
            if(const auto *actor=world.inspect(target)) {
                const double delta=terrain.space().dist(prior,actor->position);prior=actor->position;
                path+=delta;moving+=delta>1.e-5;peak=std::max(peak,actor->values.velocity);
            }
            if(const auto *actor=world.inspect(trainee)) {
                walk+=terrain.space().dist(self,actor->position);self=actor->position;
                checks=static_cast<unsigned>(actor->combat_search.field_candidate_checks);
                const auto &search=actor->combat_search;
                if(search.field_requests!=sweeps) {
                    // The lab can withhold a request or replace it by a wide
                    // sweep. Observe the decoded volume at the game boundary.
                    check(search.field_requests==sweeps+1,"Lost native sweep");
                    const double radius=search.requested.max_radius;
                    check(sweeps<obs.presets.size(),"Unsolicited area search");
                    const unsigned preset=run.task.ends_with("-wide")?unsigned(field::Sweep::Wide):obs.presets[sweeps];
                    check(radius>=field::passive_radius-.001 && radius<=ai::max_search_radius+.001,
                          "Invalid native sweep radius");
                    ++confirmed.at(preset);
                    adjusted+=std::abs(radius-field::radii[preset])>=.001;
                    executed.push_back(shape(search.requested));
                    ++sweeps;
                    footprint+=std::pow(radius/field::radii.back(),2);
                }
            } else {dead=true;break;}
        }
        const auto simulation=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
        check(bridge.settle() && bridge.training_updates()==0 && !bridge.stats().missed &&
              obs.decisions && !bridge.stats().rejected_updates,"Invalid Frozen run");
        const auto &lane=world.combat_drill()->lanes().front();
        const auto score=lane.totals();
        const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        J report={{"seed",options.seed},{"task",scenario},{"broad",broad},{"skill",drill_skill_name(lane.skill)},
            {"setup",drill_setup_name(lane.setup)},{"start",unit_start},{"target_start",target_start},
            {"second_start",other_start},{"ally_start",ally_start},{"teacher",false},{"updates",bridge.training_updates()},
            {"ticks",world.stats().ticks-begin},{"decisions",obs.decisions},{"missed",bridge.stats().missed},
            {"continuity",true},{"target_metres",path},{"target_peak_speed",peak},{"moving_ticks",moving},{"pilot_metres",walk},
            {"dead",dead},{"incoming_damage",incoming},{"damage",damage},{"other_damage",other_damage},
            {"unclassified",unclassified},{"kills",kills},{"first_damage",first_damage},
            {"score",{{"attempts",score.attempts},{"hits",score.hits},{"moving_hits",score.moving_hits},
                {"targets_seen",score.targets_seen},{"moving_decisions",score.moving_decisions},
                {"resolved",score.resolved_projectiles},{"projectile_hits",score.projectile_hits},
                {"heals",score.heals},{"hp_restored",score.effective_healing},{"sneaks",score.sneaks},
                {"openings",score.openings},{"vanishes",score.vanishes},{"judgments",score.judgments}}},
            {"eligible",obs.eligible},{"requested",obs.requested},{"admitted",obs.admitted},
            {"focus_slots",obs.slots},{"target_visible",obs.visible},{"focus_primary",obs.primary},
            {"first_seen",obs.visible?J(obs.first_seen):J(nullptr)},{"plans",obs.plans},
            {"scans",obs.scans},{"requests",obs.queries},{"native_sweeps",sweeps},
            {"first_heal",score.first_heal_ticks},{"first_hit",score.first_hit_ticks},
            {"probe_requests",bridge.stats().sense_requests},{"sweep_requests",bridge.stats().field_sweeps},
            {"candidate_checks",checks},{"predicted_footprint_cost",obs.footprint},
            {"presets",obs.presets},{"predicted_shapes",obs.proposed},{"accepted_shapes",executed},
            {"executed_sweeps",confirmed},{"resized_sweeps",adjusted},{"footprint_cost",footprint},{"seconds",elapsed}};
        report["simulation_seconds_wall"]=simulation;
        report["fast_forward"]=world.fast_forward();
        report["world_digest"]=std::to_string(world.digest());
        if(lane.ability.definition) {
            const auto &record=lane.abilities[lane.ability.slot];
            report["special"]={{"ability",lane.ability.definition->id},{"opportunities",record.opportunities},
                {"choices",record.choices},{"casts",record.casts},{"outcomes",record.outcomes}};
        }
        report["information"]=obs.information.json();
        if(world.stats().cpu.enabled)report["cpu"]=cpu(world.stats().cpu);
        if(run.trace)report["trace"]=std::move(obs.rows);
        emit(run,role,std::move(report));
        bridge.end_world();
    }
}
} // namespace curved::field_lab
