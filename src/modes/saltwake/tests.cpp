#include "modes/saltwake/match.hpp"
#include "modes/saltwake/recipe_export.hpp"
#include "modes/saltwake/layout_report.hpp"
#include "modes/saltwake/placement_report.hpp"
#include "modes/saltwake/detail_report.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
using namespace curved;
using namespace curved::saltwake;
namespace curved::saltwake {void run_mechanics_checks(const Catalog &,const Battlefield &);void run_autonomous_checks(const Catalog &,const Battlefield &);void run_scale_checks(const Catalog &,const Battlefield &,const std::filesystem::path &);void run_performance_check(const Catalog &,const Battlefield &,const std::filesystem::path &);}
namespace fs=std::filesystem;
void require(bool value,const char *message){if(!value)throw std::runtime_error(message);}
bool place_near(World &w,const Battlefield &f,Handle actor,h3::Vec point) {
    for(double x:{-1.8,1.8,0.,-2.5,2.5})for(double z:{0.,1.2,-1.2}) {
        const auto p=f.terrain.space().offset(point,x,0,z);
        const auto foot=w.walking_surface(p,point,.43);
        if(foot&&w.teleport(actor,*foot))return true;
    }return false;
}
int main(int argc,char **argv) {
    try {
        const fs::path root=argc>1?argv[1]:fs::current_path();
        const bool exporting=argc>2&&std::string_view(argv[2])=="--export-recipes";
        auto catalog=exporting?load_catalog(root/"assets",{}):load_catalog(root/"assets",{},root/"src/modes/saltwake/content",session);
        std::optional<LandscapeAuthoring> authoring;
        const bool workshop_export=argc>3&&std::string_view(argv[2])=="--workshop-recipes";
        if(workshop_export) {
            catalog.visuals.erase("saltwake:copperworks");
            catalog.visuals.erase("saltwake:workshop_access_0");
            authoring.emplace();
            author_catalog_art(catalog);
        }
        if(exporting) {
            authoring.emplace();
            catalog.landscape_content=default_landscape_content();
            author_catalog_art(catalog);
        }
        std::cout<<"catalog loaded\n"<<std::flush;const Battlefield field(catalog);const auto &s=field.terrain.space();
        std::cout<<"field: "<<field.props.size()<<" props, "<<field.terrain.nodes().size()<<" terrain nodes\n"<<std::flush;
        if(exporting){export_recipes(catalog,root/"src/modes/saltwake/content/visuals.json",root);return 0;}
        if(workshop_export){export_recipes(catalog,argv[3],{},true);return 0;}
        if(argc>2&&std::string_view(argv[2])=="--scale-check") {run_scale_checks(catalog,field,argc>3?fs::path(argv[3]):fs::path{});return 0;}
        if(argc>2&&std::string_view(argv[2])=="--autonomous-check") {run_autonomous_checks(catalog,field);return 0;}
        if(argc>3&&std::string_view(argv[2])=="--performance-check") {run_performance_check(catalog,field,argv[3]);return 0;}
        if(argc>3&&std::string_view(argv[2])=="--layout-report"){write_layout_report(field,argv[3]);return 0;}
        if(argc>3&&std::string_view(argv[2])=="--placement-report"){write_placement_report(catalog,field,root/"docs/isle-of-conquest/placement-source-controls.json",argv[3]);return 0;}
        if(argc>3&&std::string_view(argv[2])=="--detail-report"){write_detail_report(field,argv[3]);return 0;}
        if(argc>2&&std::string_view(argv[2])=="--autonomous"){run_autonomous_checks(catalog,field);return 0;}
        require(s.fermi(field.nodes[Docks].flag)[0]<0&&s.fermi(field.nodes[Hangar].flag)[0]>0,"Survey east/west convention");
        require(s.fermi(field.keeps[0].anchor)[1]<0&&s.fermi(field.keeps[1].anchor)[1]>0,"Survey north/south keeps");
        require(std::abs(s.height(field.nodes[Hangar].flag)-132.381*metres_per_source_unit)<3.,"Hangar elevation must follow survey");
        // This inland Docks shoulder was flattened by the former coarse
        // survey. The source control is about 5.6 m here; the old native
        // sample was about 3.0 m. It is away from roads and building pads.
        const double dock_shoulder=field.terrain.height(field.authored_point(-63.,37.));
        require(dock_shoulder>4.8*world_scale&&dock_shoulder<6.3*world_scale,"Fine Docks terrain restores the source-backed shoulder");
        Rules r;r.preparation=1;r.opening=2;r.capture=4;r.population_cap=6;r.resurrection_wave=20;
        Match m(catalog,field,r);std::cout<<"match initialized\n"<<std::flush;
        require(m.world().population()>=14,"Native roster and commanders");m.world().ai=false;m.watch();m.step();
        require(m.phase()==Phase::Battle&&m.scores()[0]==400,"Preparation and Retail starting reserves");
        const auto body=m.fighter(0,0);require(place_near(m.world(),field,body,field.nodes[Workshop].flag),"Workshop supported interaction approach");
        require(m.interact(body),"Begin native opening channel");for(unsigned i=0;i<7;++i)m.step();
        require(m.nodes()[Workshop].owner==0&&m.stats().captures==1,"Opening and contested ownership are separate transitions");
        require(bool(m.vehicles()[0].body),"Workshop produces a Demolisher");
        require(place_near(m.world(),field,body,field.nodes[Quarry].flag),"Quarry interaction approach");
        require(m.interact(body),"Begin Quarry opening");m.world().damage_actor(body,1.,1);m.step();
        require(!m.nodes()[Quarry].channel&&m.stats().interrupts>0,"Damage interrupts banner opening");
        const auto gate=m.gates()[1][0].body;
        require(!m.world().damage_prop(gate,50.,1),"Friendly gate damage rejected");
        require(m.world().damage_prop(gate,50.,0),"Hostile gate damage admitted");
        const auto &g=field.keeps[1].gates[0];
        const auto fire_at=s.exp(g.point,s.unit(s.log(g.point,g.approach))*28.);
        const auto rig=m.world().spawn("saltwake:slinger",0,field.terrain.surface(fire_at),g.yaw+3.14159,ActorRole::Npc);
        require(bool(rig),"Native siege actor spawn");m.world().configure_vehicle(rig);
        const auto before=m.world().object(gate)->health;
        const auto *rig_actor=m.world().inspect(rig);
        const auto &rig_def=catalog.units.at(rig_actor->base);const auto &rig_attack=catalog.attacks.at(rig_def.attack);
        const auto gate_object=std::ranges::find(m.world().objects(),gate,&WorldObject::handle);
        const auto contact=closest_body_point(*gate_object,s,s.offset(rig_actor->position,0,1.2,0));
        std::cout<<"siege admission "<<nlohmann::json{{"combat",m.world().combat},{"cooldown",rig_actor->cooldown},
            {"phase",int(rig_actor->weapon.phase)},{"range",rig_attack.reach(rig_actor->values)},
            {"minimum",rig_attack.minimum_range},{"distance",s.dist(rig_actor->position,contact)},
            {"ground_distance",s.dist(s.ground(rig_actor->position),s.ground(contact))},
            {"actor",s.fermi(rig_actor->position)},{"gate",s.fermi(gate_object->position)},
            {"health",gate_object->health},{"damageable",gate_object->damageable},{"enabled",gate_object->enabled}}.dump()<<"\n"<<std::flush;
        bool started=false;
        for(unsigned i=0;i<30&&!started;++i){started=m.world().use_primary(rig,gate);if(!started)m.step();}
        require(started,"Native siege target accepts a damageable structure");
        bool saw_glaive_visual=false,saw_glaive_sound=false;
        for(unsigned i=0;i<180;++i){
            m.step();
            for(const auto &shot:m.world().projectiles())
                saw_glaive_visual|=shot.source==rig.ref&&shot.visual=="saltwake:glaive_projectile";
            for(const auto &event:m.world().events()) {
                saw_glaive_sound|=event.sound=="saltwake:blade_throw";
                if(event.kind==Feedback::Stone)std::cout<<"projectile contact "<<nlohmann::json(s.fermi(event.position)).dump()<<"\n";
            }
        }
        require(saw_glaive_visual&&saw_glaive_sound,"A real Glaive release carries its authored projectile and sound");
        require(m.world().object(gate)->health<before,"Actual projectile collision damages gate");
        require(m.world().damage_prop(gate,r.gate_health,0),"Breach gate");m.step();
        require(m.keep_open(1)&&m.scores()[1]==350,"Breach unlocks commander and deducts 50 once");
        m.step();require(m.scores()[1]==350,"Gate penalty does not repeat");
        m.world().damage_actor(m.commander(1),r.commander_health,0);m.step();
        require(m.phase()==Phase::Complete&&m.winner()==0,"Native commander victory with positive reinforcements");
        std::cout<<"rules, channels, gate projectile and commander checks passed\n"<<std::flush;
        run_mechanics_checks(catalog,field);
        run_autonomous_checks(catalog,field);
        if(argc>3&&std::string_view(argv[2])=="--match") {
            Rules live;live.population_cap=18;live.target=24;live.preparation=30;live.opening=30;live.capture=90;
            live.gate_health=250;live.commander_health=400;live.assembly=300;
            Match battle(catalog,field,live);battle.watch();
            for(Tick i=0;i<ticks(600)&&battle.phase()!=Phase::Complete;++i) {
                battle.step();if(i%900==0)std::cout<<"bot match "<<i/30<<"s scores "<<battle.scores()[0]<<":"<<battle.scores()[1]<<" captures "<<battle.stats().captures<<"\n"<<std::flush;
            }
            const auto &st=battle.stats();fs::create_directories(fs::path(argv[3]).parent_path());
            nlohmann::json failures=nlohmann::json::array(),vehicle_positions=nlohmann::json::array();
            for(const auto &d:battle.world().path_failure_details())failures.push_back({{"tick",d.tick},{"actor",d.actor},{"from",s.fermi(d.from)},
                {"requested",s.fermi(d.requested)},{"admitted",s.fermi(d.admitted)},{"reason",d.reason},{"reached_nodes",d.search.reached_nodes},{"graph_nodes",d.search.graph_nodes}});
            for(const auto &v:battle.vehicles())if(const auto *a=battle.world().inspect(v.body))vehicle_positions.push_back({{"kind",a->base},
                {"team",v.team},{"point",s.fermi(a->position)},{"driver",a->driver.ref},{"moving",a->moving},{"route_points",a->route.size()}});
            std::ofstream(argv[3])<<nlohmann::json{{"completed",battle.phase()==Phase::Complete},{"tick",battle.now()},
                {"winner",battle.winner()},{"scores",battle.scores()},{"captures",st.captures},{"assaults",st.assaults},
                {"deaths",st.deaths},{"respawns",st.respawns},{"departures",st.departed},{"boardings",st.boardings},
                {"gates",st.gates},{"shots",battle.world().stats().shots},{"hits",battle.world().stats().hits},
                {"route_failures",battle.world().stats().path_failures},{"failure_details",failures},{"vehicles",vehicle_positions},
                {"rules",{{"starting",24},{"roster",18},{"opening_ticks",30},{"capture_ticks",90},{"gate_health",250},{"bound_seconds",600}}}}.dump(2)<<'\n';
            require(battle.phase()==Phase::Complete,"Bounded native bot match must reach a real terminal condition");
        }
        return 0;
    }catch(const std::exception &e){std::cerr<<"Isle of Conquest: "<<e.what()<<'\n';return 1;}
}
