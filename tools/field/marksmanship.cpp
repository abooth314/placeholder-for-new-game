#include "lab.hpp"
#include "measurement.hpp"
#include "flight_record.hpp"
#include "release_audit.hpp"
#include "ai/typed_io.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <chrono>
#include <numbers>
#include <random>

namespace curved::field_lab {
namespace {
constexpr auto screen="field:range-cover";
constexpr unsigned duration=360;
J position(const Actor &a) {
    const auto &p=a.position;
    return {{"position",{p.t,p.x,p.y,p.z}},{"ref",a.handle.ref},{"yaw",a.yaw},
            {"pitch",a.facing_pitch},{"hp",a.values.health()}};
}
struct Lane {
    bool distant=false,approach=false,retreat=false,brake=false,perch=false;
    bool post=false,drift=false,march=false,armed=false,wing=false;
    bool uphill=false,downhill=false,sprint=false,evade=false,cover=false,crossing=false;
    double slope=0.,speed=0.,east=0.,distance=0.,deviation=0.,bearing=0.;
    int direction=1;
    Lane(const std::string &task,std::mt19937 &rng) {
        auto at=[&](const char *label){return task.find(label)!=std::string::npos;};
        uphill=at("-uphill");downhill=at("-downhill");sprint=at("-sprint");evade=at("-evade");
        cover=at("-cover");crossing=at("-crossing");
        distant=at("-distant");approach=at("-approach");retreat=at("-retreat");brake=at("-brake");
        perch=at("-perch");post=at("-post");drift=at("-drift");
        march=task.starts_with("marks-march-");
        armed=at("-armed");
        wing=at("-wing");
        check(!wing || armed,"A team lane requires a target with visible equipment");
        check(uphill||downhill||sprint||evade||cover||crossing||at("-strafe")||
              distant||approach||retreat||brake||perch||post||drift||march,"Unknown range setup");
        auto roll=[&](double a,double b){return a+(b-a)*rng()/double(std::mt19937::max());};
        direction=rng()%2?1:-1;
        slope=(uphill?1.:downhill?-1.:0.)*roll(.14,.22);
        speed=sprint?roll(5.6,7.3):evade?roll(4.,5.7):roll(3.1,4.75);
        distance=crossing?roll(24.,31.):evade?roll(10.,18.):roll(15.,22.);
        east=cover?roll(-1.,1.):direction*roll(-11.,-3.);
        deviation=roll(-2.,2.);
        bearing=roll(-1.25,1.25);
        if(distant || approach)distance=roll(35.,46.);
        if(retreat)distance=roll(14.,22.);
        if(approach || retreat || brake)speed=roll(4.6,7.3);
        if(perch)distance=at("-short")?roll(16.,21.):at("-mid")?roll(25.,31.):
                          at("-deep")?roll(40.,46.):roll(32.,39.);
        if(post)speed=0;
        if(post || drift)distance=at("-short")?roll(7.,13.):at("-deep")?roll(28.,36.):roll(15.,23.);
        if(march)distance=at("-mid")?roll(21.,27.):at("-deep")?roll(40.,46.):roll(31.,39.);
        // A separate stationary pair preserves the existing post lanes.
        // Do not let the post-distance override shorten these trials.
        if(at("-watch")) {
            check(perch && !drift && !march && !post,"Invalid watch lane");
            post=true;speed=0.;
        }
    }
    MapRecipe map(const Catalog &catalog) const {
        MapRecipe m;
        m.id="field:range";m.name="Archery range";m.radius=58;m.curvature_radius=128;m.relief=0;
        m.generate_scenery=false;
        m.layout=TerrainLayout{.height=[gradient=slope](double,double north) {
            return 8.+gradient*std::clamp(north,-25.,25.);
        },.trail=[](double,double){return 0.;}};
        m.layout->grass_blades=false;
        for(unsigned i=0;i<catalog.factions.size();++i)
            m.layout->homes.push_back({(double(i)-2.)*7.,-33.});
        return m;
    }
};
}

// Drift and march lanes impose a lateral or longitudinal movement stick.
// The pilot receives no route,
// future turn, timing, visibility override or special release instruction.
void marksmanship(const Run &r,unsigned role) {
    const bool magic=role==3;
    check(role==1 || magic,"Range expects an Archer or Arcanist");
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    static const auto catalog=[&] {
        auto c=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(c);
        for(unsigned role:field::roles) {
            auto unit=c.units.at(profiles.at(role).base);
            unit.id="field:armed-"+std::to_string(role);
            unit.health=1200;unit.health_regen=0;
            c.units.emplace(unit.id,std::move(unit));
        }
        c.visuals.emplace(screen,VisualRecipe{screen,{{.primitive=Primitive::Box,
            .center={0,1.95f,0},.size={5.2f,3.9f,1.2f},.color={.3f,.4f,.5f},.solid=true}}});
        return c;
    }();
    for(unsigned i=0;i<r.count;++i) {
        const unsigned seed=(r.split<<30)|(r.seed+i);
        std::mt19937 rng(seed);
        const Lane lane(r.task,rng);
        Terrain terrain(lane.map(catalog),seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        std::vector<PropPlacement> props;
        if(lane.cover)props.push_back({screen,"Screen",at(0,0),0.,1.,-1,true});
        unsigned seen=0,aimed=0,first=0,moving=0,transitions=0,fast=0;
        double damage=0,walk=0,travel=0,peak=0,bolt_damage=0,hit_power=0;
        unsigned hits=0,on_move=0,first_impact=0,team_decisions=0;
        ai::AutonomousMemory memory{};
        Information info;
        J trace=J::array(),impacts=J::array(),launches=J::array(),legs=J::array();
        Handle actor{},target{};
        const bool calibration=r.task.find("-calibrate")!=std::string::npos;
        const World *current=nullptr;
        J corrections=J::array();
        auto backend=std::make_unique<Instrument>(r,[&](const ai::AutonomousInput &in,
                  const ai::AutonomousOutput &out,const field::Decision &d) {
            check(in.model==role && in.memory==memory,"Range pilot identity or recurrent discontinuity");
            memory=out.memory;
            const auto &o=in.observation;
            info.read(o,d);
            team_decisions+=d.posture[0]>0;
            unsigned visible=ai::autonomous_none;
            for(unsigned j=0;j<ai::autonomous_actor_rows;++j)
                if(o.objects[j][ai::AutoVisible] && o.typed.objects[j].identity==target.ref)visible=j;
            if(visible!=ai::autonomous_none) {
                if(!seen)first=info.policy_count;
                ++seen;aimed+=d.focus==visible;
            }
            if(calibration && d.release_window) {
                check(current,"Missing calibration clock");
                corrections.push_back({{"tick",current->stats().ticks},{"focus",o.typed.objects[d.focus].identity},
                    {"target",target.ref},{"inputs",d.release},{"yaw",out.heads[0].real()},
                    {"pitch",out.heads[0].imag()},{"turn_rate",o.self[ai::AutoLookRateLimit]}});
            }
            if(r.trace)trace.push_back({{"step",info.policy_count},{"slot",visible},{"focus",d.focus},
                {"skill_input",d.skill_input},{"skill_output",d.skill_output},{"posture",d.posture},
                {"plan",d.plan},{"skill",d.skill},{"scan",unsigned(d.sweep)},{"probe",unsigned(d.probe)},
                {"tracking",d.tracking},{"fighting",d.fighting},{"pressure",d.pressure},
                {"release_audit",release_audit(r.banks[role]->weights,out,d)},
                {"trajectory",d.trajectory},{"pursuit",d.pursuit},{"adaptation",d.adaptation},
                {"stabilize",d.stabilize},
                {"velocity",{o.self[ai::AutoVelocityForward],o.self[ai::AutoVelocityRight],o.self[ai::AutoVelocityUp]}},
                {"move",{out.heads[1].real(),out.heads[1].imag()}},{"look",{out.heads[0].real(),out.heads[0].imag()}},
                {"logits",out.request_logits},{"accepted",o.typed.self.accepted}});
        });
        auto *instrument=backend.get();
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,16,std::span<const PropPlacement>{props},false);
        current=&world;
        // Allocate the world identity in serial case order. Only independent
        // learners, physics and receipts are evaluated concurrently.
        if(r.ordered)r.ordered->opening.unlock();
        Flights flights;
        // Runes and other abilities can apply damage in the same tick as
        // a bolt. Only a resolved physical projectile can score a hit.
        flights.attach(world,r.trace,[&](const Projectile &shot) {
            if(!magic)return;
            check(shot.source==actor.ref && shot.magical,"Unexpected range projectile");
            const auto *to=world.inspect(target);
            check(to,"Lost magic target");
            ++hits;
            bolt_damage+=shot.damage;
            hit_power+=shot.charge_fraction;
            on_move+=space.norm(to->velocity_tangent)>.25;
            if(!first_impact)first_impact=unsigned(world.stats().ticks);
        });
        world.reinforce_rate=0;world.ai=world.combat=true;world.set_relation(0,1,-1,true);
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&learner,modes);
        world.set_fast_forward(r.task.find("-paced")==std::string::npos);
        const auto center=lane.distance*.5;
        actor=world.spawn(profiles.at(role).base,0,at(lane.deviation,-center),lane.bearing,ActorRole::Field);
        const auto practice=lane.armed?"field:armed-"+std::to_string(field::roles[seed%std::size(field::roles)]):
                                       "core:ai_test_target";
        target=world.spawn(practice,1,at(lane.east,center),std::numbers::pi,ActorRole::Npc);
        check(actor && target && world.learned_controls(actor) && world.externally_controlled(target) &&
              world.set_ai(target,false) && world.set_actor_value(target,Value::MoveSpeed,lane.speed) &&
              world.set_tactical_order(actor,at(0,center),52,60,false,TacticalOrder::Combat::Adaptive,{},true),
              "Range setup failed");
        // Keep the firing and target starts identical while testing the
        // formation readout. The ally cannot attack or feed the pilot
        // observations. It can still block a path or a line of fire.
        Handle ally{};
        if(lane.wing) {
            ally=world.spawn("field:armed-0",0,at(lane.deviation+lane.direction*5.,-center+5.),
                             0.,ActorRole::Npc);
            check(ally && !world.learned_controls(ally) && world.set_ai(ally,false),
                  "Cannot place an idle ally on the range");
        }
        // A stationary shooting test. No change to the target's physical
        // motion, turn limits, observations, weapon, drawing or hit rules.
        if(lane.perch)check(world.set_actor_value(actor,Value::MoveSpeed,0.),"Cannot anchor range pilot");
        auto prior=world.inspect(target)->position,origin=world.inspect(actor)->position;
        const auto start=position(*world.inspect(actor)),target_start=position(*world.inspect(target));
        const auto elevation=space.height(prior)-space.height(origin);
        check(!lane.slope || elevation*lane.slope>0.1,"Inclined range was flat or reversed");
        world.observe_actor_damage([&](const ActorDamage &event) {
            if(event.attacker!=actor.ref || event.victim!=target || event.applied<=0)return;
            const auto *to=world.inspect(target);
            const auto *from=world.inspect(actor);
            check(to && from,"Lost a range participant");
            const auto speed=space.norm(to->velocity_tangent);
            if(!magic) {
                ++hits;on_move+=speed>.25;
                if(!first_impact)first_impact=unsigned(world.stats().ticks);
            }
            damage+=event.applied;
            impacts.push_back({{"tick",world.stats().ticks},{"speed",speed},{"damage",event.applied},
                {"separation",space.dist(from->position,to->position)}});
        });
        int direction=lane.direction;
        unsigned turn=0,rest=0,stationary=0,side_ticks=0;
        unsigned advancing=0,receding=0;
        const unsigned period=lane.drift || lane.march?48+seed%41:0;
        const auto clock=std::chrono::steady_clock::now();
        for(unsigned tick=1;tick<=duration;++tick) {
            const auto *a=world.inspect(target);
            if(lane.brake && turn && !a->moving && !rest)rest=tick+28+rng()%28;
            if(lane.post || (lane.brake && rest>tick)) {
                ++stationary;
            } else if(!turn || !a->moving || (lane.evade && tick>=turn)) {
                rest=0;
                // All future legs are generated from the scenario seed and
                // target arrival alone. Actual travel still goes through collision.
                const double x=direction*(lane.evade?12.:lane.brake?10.:17.);
                double z=center+direction*(lane.crossing?4.:lane.evade?2.:0.);
                if(lane.approach || lane.retreat)
                    z=center+(direction==lane.direction?(lane.approach?-18.:18.):0.);
                const auto point=at(x,z);
                check(world.move_to(target,point),"Range route was not admitted");
                if(turn)++transitions;
                turn=tick+unsigned(8+rng()%22);
                direction=-direction;
                legs.push_back({tick,x,z});
            }
            const auto shots=world.stats().shots;
            if(lane.drift)
                instrument->sidestep((((tick-1)/period+seed)%2?1.f:-1.f)*(seed%3==0?.56f:1.45f));
            if(lane.march)
                // Backpedalling while drawing slows the body further than
                // strafing. Use a stronger stick to exercise both directions.
                instrument->advance((((tick-1)/period+seed)%2?1.f:-1.f)*(seed%3==0?1.05f:1.75f));
            world.step();
            flights.sample(world);
            a=world.inspect(target);
            const auto *pilot=world.inspect(actor);
            check(pilot && a && !a->ai && a->values.alive(),"Range actor disappeared");
            const double step=space.dist(a->position,prior);
            travel+=step;
            moving+=step/limits::step>.25;
            fast+=step/limits::step>4.5;
            side_ticks+=std::abs(space.dot(pilot->velocity_tangent,space.frame(pilot->position,pilot->yaw).east))>1.;
            if(lane.march) {
                const double forward=space.dot(pilot->velocity_tangent,space.frame(pilot->position,pilot->yaw).north);
                advancing+=forward>1.;receding+=forward< -1.;
            }
            peak=std::max(peak,step/limits::step);
            walk+=space.dist(origin,pilot->position);
            prior=a->position;origin=pilot->position;
            if(world.stats().shots>shots) {
                check(world.stats().shots==shots+1,"Multiple simultaneous range projectiles");
                const auto frame=space.frame(origin,pilot->yaw);
                launches.push_back({{"tick",tick},{"target_speed",space.norm(a->velocity_tangent)},
                    {"speed",space.norm(pilot->velocity_tangent)},{"pitch",pilot->facing_pitch},
                    {"side",space.dot(pilot->velocity_tangent,frame.east)},{"separation",space.dist(origin,prior)}});
            }
        }
        const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-clock).count();
        const auto &stats=world.stats();
        const auto miss=magic?stats.projectile_magic_missed+stats.projectile_magic_expired:
                              stats.projectile_arrows_missed;
        const auto shield=stats.projectile_arrows_shielded;
        const auto flying=world.projectiles().size();
        check(learner.settle() && !learner.stats().missed && !learner.training_updates() &&
              world.errors().empty() && !info.unbound && info.policy_count==duration/ai::decision_ticks,
              "Unqualified range round");
        if(!(lane.post?(travel<.01 && !moving && !on_move):(travel>8 && moving>60)) ||
              stats.projectile_overflow || (!lane.armed && shield) ||
              launches.size()!=stats.shots || stats.shots!=hits+miss+shield+flying)
            throw std::runtime_error("Range check failed "+r.task+" seed "+std::to_string(seed)+
                " target "+practice+" metres "+std::to_string(travel)+" ticks "+std::to_string(moving)+
                " shots "+std::to_string(stats.shots)+" hits "+std::to_string(hits)+
                " misses "+std::to_string(miss)+" flying "+std::to_string(flying)+
                " shield "+std::to_string(stats.projectile_arrows_shielded)+
                " overflow "+std::to_string(stats.projectile_overflow));
        const auto &l=learner.stats();
        J row={{"seed",seed},{"task","marks"},{"start",start},{"target_start",target_start},
            {"setup",{{"slope",lane.slope},{"speed",lane.speed},{"evade",lane.evade},
                {"cover",lane.cover},{"cross",lane.crossing},{"direction",lane.direction}}},
            {"legs",std::move(legs)},
            {"elevation",elevation},{"target_metres",travel},{"pilot_metres",walk},{"target_peak_speed",peak},
            {"moving_ticks",moving},{"fast_ticks",fast},{"visibility",seen},{"first_seen",first},{"aimed",aimed},
            {"turns",transitions},{"first_hit",first_impact},{"damage",damage},{"ticks",duration},{"dead",false},
            {"impacts",std::move(impacts)},{"launches",std::move(launches)},{"teacher",false},
            {"decisions",info.policy_count},{"information",info.json()},{"sweep_requests",l.field_sweeps},
            {"probe_requests",l.sense_requests},{"missed",l.missed},{"updates",learner.training_updates()},
            {"continuity",true},{"world_digest",std::to_string(world.digest())},{"seconds",seconds},
            {"score",{{"attempts",stats.shots},{"hits",hits},{"moving_hits",on_move},{"projectile_hits",hits},
                      {"resolved",hits+miss+shield},{"misses",miss},{"in_flight",flying},{"hp_restored",0.}}}};
        if(lane.armed)row["score"]["shielded"]=shield;
        if(magic) {
            row["score"]["expired"]=stats.projectile_magic_expired;
            row["score"]["bolt_hit_damage_before_mitigation"]=bolt_damage;
            row["score"]["bolt_hit_charge_sum"]=hit_power;
            row["setup"]["damage_includes_abilities"]=true;
        }
        row["setup"]["post"]=lane.post;
        if(lane.armed)row["setup"]["target"]=practice;
        if(lane.wing) {
            const auto *wing=world.inspect(ally);
            check(wing && !wing->ai && wing->values.alive(),"Lost the passive range ally");
            row["setup"]["ally"]=position(*wing);
            row["team_decisions"]=team_decisions;
        }
        row["setup"]["imposed_footwork"]=lane.drift;
        row["setup"]["sidestep_ticks"]=period;
        row["lateral_ticks"]=side_ticks;
        if(lane.drift) {
            // A freshly randomized pilot may issue commands that prevent
            // its stick from moving the body. A learning curve counts every
            // such round and reports actual motion separately. Ordinary
            // skill qualification must still fail on a motionless pilot.
            const bool moved=walk>8 && side_ticks>60;
            if(r.task.ends_with("-motionaudit"))row["sidestep_qualified"]=moved;
            else check(moved,"Sidestep intervention never moved the shooter");
        }
        if(lane.march) {
            if(walk<=8 || advancing<=45 || receding<=45)
                throw std::runtime_error("Missing advance or retreat seed "+std::to_string(seed)+
                    " forward "+std::to_string(advancing)+" reverse "+std::to_string(receding)+
                    " metres "+std::to_string(walk));
            row["setup"]["imposed_forward"]=true;
            row["advancing_ticks"]=advancing;
            row["receding_ticks"]=receding;
        }
        if(lane.brake)check(stationary>15 && duration-moving>15,"Stop-and-go trial never stopped");
        if(lane.perch)check(walk<.01,"Stationary range pilot moved off the firing line");
        row["pause_ticks"]=stationary;row["stationary_ticks"]=duration-moving;
        row["flights"]=flights.summary(world);
        flights.collect(row);
        if(calibration)row["corrections"]=std::move(corrections);
        unsigned counted=0,strikes=0,missed=0,blocked=0;
        for(const auto &role:row["flights"][0])
            for(const auto &band:role) {
                counted+=band.at("launched").get<unsigned>();
                strikes+=band.at("hit").get<unsigned>();
                blocked+=band.at("shield").get<unsigned>();
                missed+=band.at("miss").get<unsigned>()+band.at("expired").get<unsigned>();
            }
        check(counted==stats.shots && strikes==hits && missed==miss && blocked==shield,
              "Range flight log differs from physical outcomes");
        if(r.trace) {
            row["trace"]=std::move(trace);
            row["releases"]=flights.take();
        }
        emit(r,role,std::move(row));
        learner.end_world();
    }
}
} // namespace curved::field_lab
