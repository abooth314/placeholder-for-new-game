#include "modes/saltwake/match.hpp"
#include "modes/saltwake/layout_report.hpp"
#include <cmath>
#include <chrono>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved::saltwake {
void run_performance_check(const Catalog &catalog,const Battlefield &field,const std::filesystem::path &output) {
    using J=nlohmann::json;using Clock=std::chrono::steady_clock;
    Rules rules;rules.population_cap=40;rules.preparation=1;
    Match match(catalog,field,rules);match.watch();match.world().ai=false;match.world().combat=false;
    // The common opening has grounded rosters and moving, furnished gunships.
    // Isolate that native cost from AI and the GPU, with matched state digests.
    for(unsigned i=0;i<15;++i)match.step();
    const auto initial=match.world().digest();std::vector<double> samples;J digests=J::array();
    for(unsigned i=0;i<90;++i) {
        const auto started=Clock::now();match.step();
        samples.push_back(std::chrono::duration<double,std::milli>(Clock::now()-started).count());
        if((i+1)%30==0)digests.push_back(std::to_string(match.world().digest()));
    }
    double sum=0;for(const double x:samples)sum+=x;auto sorted=samples;std::ranges::sort(sorted);
    std::filesystem::create_directories(output.parent_path());
    std::ofstream(output)<<J{{"scene","80 grounded fighters, two moving furnished gunships, AI/combat disabled"},
        {"actors",match.world().population()},{"props",field.props.size()},{"warmup_ticks",15},{"measured_ticks",90},
        {"initial_digest",std::to_string(initial)},{"digests_every_30_ticks",digests},
        {"mean_tick_ms",sum/samples.size()},{"p95_tick_ms",sorted[85]},{"max_tick_ms",sorted.back()},{"samples_ms",samples},
        {"qualification","CPU simulation/mode update only. Rendered frame rate and AI routing require their own measurements."}}.dump(2)<<'\n';
    std::cout<<"moving gunship native mean "<<sum/samples.size()<<" ms, p95 "<<sorted[85]<<" ms\n"<<std::flush;
}

void run_scale_checks(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &output) {
    using J=nlohmann::json;
    const auto check=[](bool value,const char *message) { if(!value)throw std::runtime_error(message); };
    const auto &space=field.terrain.space();
    const double source_keep_distance=std::hypot(1255.5-320.,-763.4+831.929);
    const double actual=space.dist(space.ground(field.keeps[0].anchor),space.ground(field.keeps[1].anchor));
    check(std::abs(actual/(source_keep_distance*metres_per_source_unit)-1.)<.01,"Keep spacing must match yard-calibrated source controls");
    check(std::abs(space.radius()-curvature)<1e-8,"Map curvature follows the physical scale");
    const auto workshop=std::ranges::find(field.props,"saltwake:copperworks",&PropPlacement::visual);
    check(workshop!=field.props.end()&&std::abs(workshop->scale-world_scale)<1e-10,"Workshop visual/collision scale follows the survey");
    Rules rules;rules.population_cap=2;rules.preparation=1;rules.opening=2;rules.capture=3;rules.assembly=3;
    Match match(catalog,field,rules);auto &world=match.world();
    world.ai=false;match.watch();match.step();world.combat=false;
    const auto rider=match.fighter(0,0);
    const auto flag=field.nodes[Workshop].flag;
    check(world.teleport(rider,space.offset(flag,-1.8,0,0))&&match.interact(rider),"Scale fixture physically reaches the Workshop banner");
    for(unsigned i=0;i<12;++i)match.step();
    const auto engine=match.vehicles()[4].body;
    check(bool(engine),"Workshop actually produces its delayed Siege Engine");
    const auto start=world.inspect(engine)->position;
    check(space.dist(start,field.vehicle_pads[4])<.3,"Siege Engine starts on the assembly floor rather than an outside row");
    check(world.indoors(start),"Siege Engine spawn is inside the Workshop bay");
    bool boarded=false;
    const double engine_radius=catalog.units.at("saltwake:ram").radius;
    for(double x:{-engine_radius-.8,engine_radius+.8,0.}) {
        const auto p=field.local(start,workshop_heading,x,0.,0.);
        const auto foot=world.walking_surface(p,start,.43);
        if(foot&&world.teleport(rider,*foot)&&match.possess(rider)&&world.board_vehicle(rider,engine)){boarded=true;break;}
    }
    check(boarded&&world.possessed()==engine,"Player boards the real engine inside the bay");
    double travelled=0.;unsigned steps=0;
    J waypoints=J::array();
    const auto drive=[&](h3::Vec requested) {
        const auto goal=world.walking_surface(requested,requested,catalog.units.at("saltwake:ram").radius);
        if(!goal) {
            std::cout<<"Missing engine waypoint "<<J(space.fermi(requested)).dump()<<" terrain body clear "
                <<field.terrain.body_clear(requested,engine_radius*2)<<'\n';
            const double step=body_step_clearance(engine_radius);
            const auto feet=space.offset(requested,0,step,0);
            for(const auto &object:world.objects())if(object.enabled&&object_body_overlap(object,space,feet,engine_radius,engine_radius*2-step))
                std::cout<<"Engine waypoint blocked by "<<object.base<<" "<<object.name<<'\n';
        }
        check(bool(goal),"Vehicle apron has a supported destination");
        for(unsigned tick=0;tick<1800&&space.dist(world.inspect(engine)->position,*goal)>.55;++tick) {
            const auto from=world.inspect(engine)->position;
            const auto frame=space.frame(from);const auto delta=space.log(from,*goal);
            const double east=space.dot(delta,frame.east),north=space.dot(delta,frame.north),length=std::hypot(east,north);
            world.player_intent({.east=east/length,.north=north/length});match.step();++steps;
            travelled+=space.dist(from,world.inspect(engine)->position);
        }
        world.player_intent({});
        const double remaining=space.dist(world.inspect(engine)->position,*goal);
        waypoints.push_back({{"goal",space.fermi(*goal)},{"actual",space.fermi(world.inspect(engine)->position)},{"remaining_m",remaining}});
        if(remaining>=.55) {
            if(!output.empty())std::ofstream(output)<<J{{"passed",false},{"travelled_m",travelled},{"waypoints",waypoints}}.dump(2)<<'\n';
            throw std::runtime_error("Siege Engine could not physically drive through the bay and apron; remaining "+std::to_string(remaining));
        }
    };
    // Ordinary player intents cross the door, the entire apron and the ground
    // join. No teleport, path shortcut or disabled collision advances the rig.
    drive(field.authored_local(field.landmarks[0],workshop_heading,-.5,.80,1.587));
    drive(field.authored_local(field.landmarks[0],workshop_heading,-2.0,.80,1.587));
    drive(field.terrain.surface(field.authored_local(field.landmarks[0],workshop_heading,-15.,0,1.587)));
    check(travelled>30.&&!world.indoors(world.inspect(engine)->position),"Engine leaves the scaled Workshop under physical control");
    check(world.leave_vehicle(rider),"Driver can disembark after leaving the Workshop");
    const J receipt{{"passed",true},{"metres_per_source_unit",metres_per_source_unit},{"linear_enlargement",world_scale},
        {"area_enlargement",world_scale*world_scale},{"curvature_m",space.radius()},
        {"source_keep_centre_distance_units",source_keep_distance},{"keep_centre_distance_m",actual},
        {"bay_clear_width_m",2.776*world_scale},{"bay_clear_height_m",(3.387-.80)*world_scale},
        {"engine_radius_m",catalog.units.at("saltwake:ram").radius},{"engine_spawn",space.fermi(start)},
        {"engine_driven_distance_m",travelled},{"movement_steps",steps},{"waypoints",waypoints},
        {"vehicle_dimensions","Procedural vehicle widths fitted to pinned client mesh envelopes and display scales, with matching larger native body capsules. Physical movement speeds remain prototype rules."}};
    if(!output.empty()) {std::filesystem::create_directories(output.parent_path());std::ofstream(output)<<receipt.dump(2)<<'\n';}
    std::cout<<"yard-calibrated island and physical Workshop vehicle exit passed: "<<travelled<<" m\n"<<std::flush;
}
} // namespace curved::saltwake
