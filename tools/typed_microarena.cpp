#include "typed_microarena.hpp"
#include "ai/combat_learner.hpp"
#include "ai/field_query.hpp"
#include "ai/typed_io.hpp"
#include "ai/typed_policy.hpp"
#include "modes/pack_match.hpp"
#include "sim/autonomous_demonstration.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace curved::typed_microarena {
namespace {
using Json=nlohmann::json;
constexpr std::array units{"core:swordsman","core:archer","core:cleric","core:arcanist",
                           "core:catapult","core:oathkeeper","core:infiltrator"};
constexpr std::array names{"mount-long","mount-near","navigation-raw","navigation-route","capture","capture-bait",
                           "goal-allocation","focus-support","cover-reacquire","defend-post"};
constexpr std::string_view wall_id="micro:wall";
void require(bool value,std::string_view message) { if(!value)throw std::runtime_error(std::string(message)); }
bool captures(Scenario s){return s==Scenario::Capture||s==Scenario::CaptureBait||s==Scenario::GoalAllocation||s==Scenario::DefendPost;}
bool combats(Scenario s){return s==Scenario::FocusSupport||s==Scenario::CoverReacquire;}
void press(ai::AutonomousAction &a,const ai::AutonomousObservation &o,ai::AutonomousTrigger t){
    if(o.trigger_mask&(1U<<t))a.triggers|=1U<<t;
}
std::string hex(std::uint64_t h){std::ostringstream s;s<<std::hex<<h;return s.str();}
std::uint64_t hash_text(std::string_view text){std::uint64_t h=14695981039346656037ULL;for(unsigned char c:text){h^=c;h*=1099511628211ULL;}return h;}
template<class T>std::uint64_t annotation_digest(std::span<const T> values){std::uint64_t h=14695981039346656037ULL;
    for(auto b:std::as_bytes(values)){h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL;}return h;}
std::uint64_t counter_hash(const Spec &s,std::string_view tag) {
    auto h=hash_text("typed-microarena-physical-v2/fnv1a64-splitmix-v1");
    for(std::uint32_t word:{s.seed,s.layout,static_cast<unsigned>(s.scenario)})for(unsigned byte=0;byte<4;++byte){h^=(word>>(8*byte))&255U;h*=1099511628211ULL;}
    for(unsigned char c:tag){h^=c;h*=1099511628211ULL;}
    h=(h^(h>>30))*0xbf58476d1ce4e5b9ULL;h=(h^(h>>27))*0x94d049bb133111ebULL;return h^(h>>31);
}
Json make_recipe(const Spec &s) {
    if(s.distant_defense && s.scenario!=Scenario::DefendPost)throw std::invalid_argument("Distant deployment requires post defense");
    const std::string schema=s.distant_defense?"typed-microarena-physical-v4-distant-defense":
        s.scenario==Scenario::CoverReacquire?"typed-microarena-physical-v3-cover-arrival-los":"typed-microarena-physical-v2";
    Json repair=nullptr;
    const auto jitter=[&](std::string_view tag,double width){return width*(2.*double(counter_hash(s,tag)>>11)/9007199254740992.-1.);};
    const double family=s.layout/4,shift=(int(s.layout%4)-1.5)*.6+.75*family;
    const double distance=(s.scenario==Scenario::MountLong?38.+2*family:s.scenario==Scenario::MountNear?5.+family:24.+1.25*family)+jitter("journey.range",1.);
    constexpr std::array yaw_bases{0.,std::numbers::pi/2,-std::numbers::pi/2,std::numbers::pi};
    Json data={{"terrain",{{"radius",48.},{"height",2.},{"curvature_radius",128.}}},
        {"trainee",{{"fermi",{shift+jitter("trainee.lateral",.8),-distance*.5}},{"yaw",yaw_bases[s.layout%4]+jitter("trainee.yaw",.5)}}},
        {"exit",nullptr},{"wall",nullptr},{"enemy",nullptr},{"patient",nullptr},{"teammate",nullptr},{"sites",Json::array()},
        {"control",nullptr},{"cover_enable_tick",nullptr}};
    if(!captures(s.scenario))data["exit"]={{"fermi",{shift+jitter("exit.lateral",.8),distance*.5}},{"use_radius",1.5}};
    if(s.scenario==Scenario::NavigationRaw||s.scenario==Scenario::NavigationRoute||s.scenario==Scenario::CoverReacquire) {
        const double e=jitter("wall.east",.5),n=jitter("wall.north",.5),width=10+family+jitter("wall.width",.5);
        data["wall"]={{"fermi",{e,n}},{"width",width},{"height",3.},{"depth",.8+.1*family+jitter("wall.depth",.1)},
            {"yaw",jitter("wall.yaw",.1)},{"initially_enabled",s.scenario!=Scenario::CoverReacquire}};
        if(s.scenario==Scenario::CoverReacquire){
            const double east=e+width*.5+2.75+jitter("cover.exit.lateral",.4),depth=data.at("wall").at("depth").get<double>(),yaw=data.at("wall").at("yaw").get<double>();
            repair={{"kind","cover-arrival-region-los-v1"},{"legacy_exit_fermi",{east,n-1.5+jitter("cover.exit.north",.3)}},
                {"scope","Only CoverReacquire Exit north position and its admission checks change; counterhash draws and other scenarios remain v2"}};
            // Put the whole accepted arrival region beyond the rotated wall,
            // rather than only placing its center east of a corner. Native
            // conservative collider bounds below must confirm this separation.
            const double north_extent=std::abs(std::sin(yaw))*width*.5+std::abs(std::cos(yaw))*depth*.5;
            data["exit"]["fermi"]={east,n+north_extent+2.75+jitter("cover.exit.north",.3)};
            data["cover_enable_tick"]=48+counter_hash(s,"cover.enable_tick")%25;}
    }
    if(captures(s.scenario)) {
        data["control"]={{"channel_ticks",30},{"claim_ticks",s.scenario==Scenario::DefendPost?240:60}};
        if(s.scenario==Scenario::GoalAllocation){Json point={-7.+shift+jitter("covered.lateral",.8),2.+family+jitter("covered.range",1.)};
            data["sites"].push_back({{"fermi",point},{"radius",2.},{"owner",0}});
            data["teammate"]={{"fermi",point},{"yaw",jitter("teammate.yaw",.5)}};}
        // An additional relief exercise leaves the original near-post test
        // and victory criterion intact. The enemy still has to channel.
        const double post=s.distant_defense?14.+family:s.scenario==Scenario::DefendPost?-4.:8.+family;
        Json point={shift+jitter("site.lateral",.8),post+jitter("site.range",1.)};
        data["sites"].push_back({{"fermi",point},{"radius",2.},{"owner",s.scenario==Scenario::DefendPost?0:-1}});
        if(s.scenario==Scenario::DefendPost)data["enemy"]={{"fermi",point},{"yaw",jitter("enemy.yaw",.5)},{"channel_site",0},{"health",600.}};
    }
    if(s.scenario==Scenario::CaptureBait||combats(s.scenario))data["enemy"]={
        {"fermi",{(s.scenario==Scenario::CaptureBait?12.+shift+family:shift)+jitter("enemy.lateral",.8),
            (s.scenario==Scenario::CaptureBait?-2.:8.+family)+jitter("enemy.range",1.)}},
        {"yaw",std::numbers::pi+jitter("enemy.yaw",.5)},{"health",600.}};
    if(s.scenario==Scenario::FocusSupport)data["patient"]={{"fermi",{shift+1.8+jitter("patient.lateral",.8),1.+family+jitter("patient.range",1.)}},
        {"yaw",jitter("patient.yaw",.5)},{"max_health",150.},{"health",45.+40.*double(counter_hash(s,"patient.health")>>11)/9007199254740992.}};
    Json result={{"schema",schema},{"generator","fnv1a64-splitmix-counter-v1"},{"seed",s.seed},{"layout",s.layout},
        {"scenario",name(s.scenario)},{"requested",data},{"requested_geometry_fnv1a64",hex(hash_text(schema+":"+data.dump()))}};
    if(!repair.is_null())result["repair"]=std::move(repair);
    return result;
}

struct Scene {
    const Spec &spec;
    Json physical;
    Catalog catalog;
    MapRecipe recipe;
    std::unique_ptr<Terrain> terrain;
    std::unique_ptr<World> world;
    MatchDefinition rules;
    std::unique_ptr<PackMatchSession> match;
    Handle trainee{},enemy{},patient{},teammate{},wall{};
    h3::Vec goal{};
    std::optional<h3::Vec> arrival_position;
    std::optional<bool> arrival_enemy_los;
    bool arrived=false,ever_seen=false,lost=false,reacquired=false;
    unsigned reacquired_tick=0;
    double hostile_damage=0,collateral_damage=0,incoming_damage=0,damage_after_reacquire=0;
    unsigned damage_events=0,arrival_tick=0,first_damage_tick=0,first_heal_tick=0,all_capture_tick=0,first_defense_tick=0,defended_events=0,captured_events=0;
    unsigned opposing_interruptions=0,opposing_assaults=0,first_interruption_tick=0;
    void admit(bool accepted,std::string_view reason) const {
        if(!accepted)throw AdmissionError({{"schema","typed-microarena-admission-failure-v1"},{"failure_kind","fixture_admission"},
            {"reason",reason},{"role_index",spec.role},{"physical_recipe",physical},{"policy_score",nullptr}});
    }
    Scene(const std::filesystem::path &assets,const Spec &s):spec(s),physical(make_recipe(s)),catalog(load_catalog(assets,{},assets/"testingroom")) {
        author_combat_drill(catalog);
        const auto &requested=physical.at("requested");const auto &wall_recipe=requested.at("wall");
        if(!wall_recipe.is_null())catalog.visuals.emplace(std::string(wall_id),VisualRecipe{std::string(wall_id),{{.primitive=Primitive::Box,
            .center={0,1.5f,0},.size={wall_recipe.at("width").get<float>(),3,wall_recipe.at("depth").get<float>()},.color={.4f,.4f,.4f},.solid=true}}});
        recipe.id="micro:"+std::string(name(s.scenario));recipe.name="Synthetic policy microarena";
        recipe.radius=48;recipe.relief=0;recipe.curvature_radius=128;recipe.generate_scenery=false;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        recipe.layout->grass_blades=false;
        for(unsigned team=0;team<catalog.factions.size();++team)recipe.layout->homes.push_back({(double(team)-2)*8.,-27.});
        terrain=std::make_unique<Terrain>(recipe,s.seed,128,49);
        const auto at=[&](double e,double n){return terrain->surface(terrain->space().from_fermi(e,n));};
        const auto point=[&](const Json &row){return at(row.at("fermi").at(0).get<double>(),row.at("fermi").at(1).get<double>());};
        goal=point(requested.at("exit").is_null()?requested.at("sites").back():requested.at("exit"));
        std::vector<PropPlacement> props;
        if(!wall_recipe.is_null())props.push_back({std::string(wall_id),"Micro wall",point(wall_recipe),wall_recipe.at("yaw").get<double>(),1.,-1,wall_recipe.at("initially_enabled").get<bool>()});
        world=std::make_unique<World>(catalog,*terrain,false,24,std::span<const PropPlacement>{props},false);
        world->reinforce_rate=0;world->ai=world->combat=true;world->set_fast_forward(true);world->set_relation(0,1,-1,true);
        for(const auto &prop:world->objects())if(prop.name=="Micro wall")wall=prop.handle;
        admit(wall_recipe.is_null()||bool(wall),"wall_deployment_failed");
        trainee=world->spawn(units[s.role],0,point(requested.at("trainee")),requested.at("trainee").at("yaw").get<double>());
        admit(bool(trainee),"trainee_deployment_failed");
        admit(world->set_tactical_order(trainee,world->inspect(trainee)->position,0,0,true,TacticalOrder::Combat::Adaptive),"controller_admission_failed");
        if(captures(s.scenario)) {
            rules.id="micro:capture";rules.name="Synthetic native capture";rules.capabilities={"control"};
            rules.control.teams=static_cast<unsigned>(catalog.factions.size());rules.control.sites=s.scenario==Scenario::GoalAllocation?2:1;
            rules.control.channel=requested.at("control").at("channel_ticks").get<unsigned>();rules.control.claim=requested.at("control").at("claim_ticks").get<unsigned>();rules.control.cap=1000;rules.control.limit=s.horizon_seconds*30+30;
            rules.control.intervals.assign(rules.control.sites+1,30);rules.control.income.assign(rules.control.sites+1,1);
            rules.control.income[0]=0;
            if(s.scenario==Scenario::GoalAllocation) {
                const auto &site=requested.at("sites").front();
                rules.objectives.push_back({.id="covered",.label="Covered post",.point={site.at("fermi").at(0).get<double>(),site.at("fermi").at(1).get<double>()},.radius=2.,.owner=0});
                teammate=world->spawn("core:swordsman",0,point(requested.at("teammate")),requested.at("teammate").at("yaw").get<double>(),ActorRole::Npc);
                admit(bool(teammate)&&world->set_ai(teammate,false),"teammate_deployment_failed");
            }
            const auto &site=requested.at("sites").back();
            rules.objectives.push_back({.id="goal",.label="Objective post",.point={site.at("fermi").at(0).get<double>(),site.at("fermi").at(1).get<double>()},
                                       .radius=2.,.owner=site.at("owner").get<int>()});
            match=std::make_unique<PackMatchSession>(*world,rules);
            match->advance();
            if(s.scenario==Scenario::DefendPost) {
                enemy=world->spawn("core:ai_test_target",1,point(requested.at("enemy")),requested.at("enemy").at("yaw").get<double>(),ActorRole::Npc);
                admit(bool(enemy)&&world->set_ai(enemy,false)&&match->request_channel(enemy,0),"opposing_capture_channel_admission_failed");
            }
        } else {
            world->set_autonomous_object_handlers([this](Handle pilot,Handle,std::vector<AutonomousObject> &objects){
                if(pilot!=trainee)return;
                objects.push_back({.id=autonomous_object_id(AutonomousKind::Exit,1),.kind=AutonomousKind::Exit,
                    .point=goal,.team=0,.knowledge=AutonomousKnowledge::Public,.interactable=true,.use_radius=1.5});
            },[this](Handle pilot,Handle body,std::uint64_t id,ai::Credit){
                const auto *actor=world->inspect(body);
                if(pilot!=trainee||body!=pilot||!actor||actor->mount.traveling()||
                   id!=autonomous_object_id(AutonomousKind::Exit,1)||terrain->space().dist(actor->position,goal)>1.5)return false;
                arrived=true;if(!arrival_tick){arrival_tick=static_cast<unsigned>(world->stats().ticks);arrival_position=actor->position;
                    if(spec.scenario==Scenario::CoverReacquire)if(const auto *target=world->inspect(enemy))
                        arrival_enemy_los=world->visible_at(terrain->space().offset(actor->position,0,1.55,0),terrain->space().offset(target->position,0,1.23,0));}
                return true;
            });
        }
        if(s.scenario==Scenario::CaptureBait||combats(s.scenario)) {
            enemy=world->spawn("core:ai_test_target",1,point(requested.at("enemy")),requested.at("enemy").at("yaw").get<double>(),ActorRole::Npc);
            admit(bool(enemy)&&world->set_ai(enemy,false),"target_deployment_failed");
        }
        if(enemy)admit(world->set_actor_value(enemy,Value::MaxHealth,requested.at("enemy").at("health").get<double>())&&
            world->set_actor_value(enemy,Value::HealthCurrent,requested.at("enemy").at("health").get<double>())&&world->set_actor_value(enemy,Value::HealthRegen,0.),"target_health_admission_failed");
        if(s.scenario==Scenario::FocusSupport) {
            patient=world->spawn("core:ai_test_target",0,point(requested.at("patient")),requested.at("patient").at("yaw").get<double>(),ActorRole::Npc);
            admit(bool(patient)&&world->set_ai(patient,false),"patient_deployment_failed");
            admit(world->set_actor_value(patient,Value::MaxHealth,requested.at("patient").at("max_health").get<double>())&&
                world->set_actor_value(patient,Value::HealthCurrent,requested.at("patient").at("health").get<double>())&&world->set_actor_value(patient,Value::HealthRegen,0.),"patient_health_admission_failed");
        }
        // Inspect accepted native starts before any teacher or policy decision.
        // Hash only instantiated physical values, never IDs/role/seed metadata.
        physical["admitted"]=requested;auto &admitted=physical["admitted"];Json checks=Json::array();
        const auto native_point=[](h3::Vec p){return Json::array({p.t,p.x,p.y,p.z});};
        const auto actor_start=[&](std::string_view key,Handle handle){if(!handle)return;
            const auto *actor=world->inspect(handle);admit(actor!=nullptr,"admitted_actor_missing");
            const double radius=catalog.units.at(actor->base).radius;
            const auto footing=world->walking_surface(actor->position,actor->position,radius);
            auto &row=admitted[std::string(key)];row["native_point"]=native_point(actor->position);row["native_fermi"]=terrain->space().fermi(actor->position);row["yaw"]=actor->yaw;
            if(key=="patient"||key=="enemy"){row["health"]=actor->values.health();row["max_health"]=actor->values.effective(Value::MaxHealth);}
            admit(terrain->space().valid(actor->position)&&footing&&terrain->space().dist(*footing,actor->position)<.05,"actor_start_support_or_clearance_failed");
            checks.push_back({{"actor",key},{"native_support_and_clearance",true},{"radius",radius}});
        };
        actor_start("trainee",trainee);actor_start("enemy",enemy);actor_start("patient",patient);actor_start("teammate",teammate);
        const double radius=catalog.units.at(units[s.role]).radius;
        if(wall) {
            for(const auto &object:world->objects())if(object.handle==wall){admitted["wall"]["native_point"]=native_point(object.position);admitted["wall"]["yaw"]=object.yaw;}
            admitted["wall"]["width"]=wall_recipe.at("width").get<float>();admitted["wall"]["depth"]=wall_recipe.at("depth").get<float>();
            if(s.scenario==Scenario::CoverReacquire)admit(world->set_prop_enabled(wall,true),"cover_wall_clearance_probe_enable_failed");
        }
        const auto goal_footing=world->walking_surface(goal,goal,radius);
        admit(goal_footing&&terrain->space().dist(*goal_footing,goal)<.05,"goal_support_or_clearance_failed");
        checks.push_back({{"goal_native_support_and_clearance",true},{"wall_enabled_for_clearance_probe",bool(wall)}});
        if(s.scenario==Scenario::CoverReacquire) {
            const auto &space=terrain->space();const auto *target=world->inspect(enemy);
            admit(space.hyperbolic()&&target,"cover_arrival_proof_requires_hyperbolic_native_target");
            double max_wall_z=-std::numeric_limits<double>::infinity();unsigned colliders=0;
            for(const auto &object:world->objects())if(object.handle==wall)for(unsigned i=0;i<object.colliders.size();++i){
                const auto &bounds=collider_geometry(object,space,i).projected;
                admit(bounds.bounded&&std::isfinite(bounds.max_z)&&bounds.max_z<1,"cover_wall_projection_not_conservatively_bounded");
                max_wall_z=std::max(max_wall_z,bounds.max_z);++colliders;
            }
            admit(colliders>0,"cover_wall_has_no_native_colliders");
            const double wall_north=space.radius()*std::atanh(max_wall_z),use_radius=requested.at("exit").at("use_radius").get<double>();
            const double arrival_min_north=space.fermi(goal)[1]-use_radius,target_north=space.fermi(target->position)[1];
            // Fermi north is1-Lipschitz in this native hyperbolic metric. Thus
            // this bounds EVERY point of the accepted native arrival ball.
            // Native conservative Klein z/t collider bounds give an enclosing
            // geodesic halfspace; rays between two points north of it cannot
            // intersect the wall, because Klein geodesics are straight lines.
            admit(arrival_min_north-radius>wall_north+.05&&target_north>wall_north+.05,"cover_whole_arrival_region_not_separated_from_wall");
            const double maximum_ray_length=space.dist(goal,target->position)+use_radius+1.55+1.23;
            const double min_endpoint_height=2.+.7;
            const double ray_height_lower_bound=space.radius()*std::asinh(std::sinh(min_endpoint_height/space.radius())/
                std::cosh(maximum_ray_length/(2*space.radius())));
            admit(ray_height_lower_bound>2.05,"cover_arrival_geodesic_not_clear_of_flat_terrain");
            unsigned native_rays=0,supported_probes=0,legacy_blocked=0,legacy_admissible=0;Json witness=nullptr;
            for(double ring:{0.,.75,use_radius})for(unsigned direction=0;direction<(ring==0?1U:32U);++direction){
                const double angle=2*std::numbers::pi*direction/32;
                const auto probe=terrain->surface(space.offset(goal,ring*std::cos(angle),0,ring*std::sin(angle)));
                const auto supported=world->walking_surface(probe,probe,radius);
                admit(supported&&space.dist(*supported,probe)<.05,"cover_arrival_region_support_probe_failed");++supported_probes;
                for(double eye:{.7,1.55})for(double chest:{1.1,1.23}){
                    admit(world->visible_at(space.offset(probe,0,eye,0),space.offset(target->position,0,chest,0)),"cover_arrival_region_native_los_probe_blocked");++native_rays;}
            }
            const auto &old=physical.at("repair").at("legacy_exit_fermi");const auto old_goal=at(old.at(0).get<double>(),old.at(1).get<double>());
            for(double ring:{0.,.75,use_radius-.01})for(unsigned direction=0;direction<(ring==0?1U:32U);++direction){
                const double angle=2*std::numbers::pi*direction/32;
                const auto probe=terrain->surface(space.offset(old_goal,ring*std::cos(angle),0,ring*std::sin(angle)));
                const auto footing=world->walking_surface(probe,probe,radius);const double old_distance=space.dist(probe,old_goal);
                if(!footing||space.dist(*footing,probe)>=.05||old_distance>use_radius)continue;++legacy_admissible;
                if(!world->visible_at(space.offset(probe,0,1.55,0),space.offset(target->position,0,1.23,0))){++legacy_blocked;
                    if(witness.is_null())witness={{"native_point",native_point(probe)},{"fermi",space.fermi(probe)},
                        {"distance_to_legacy_exit",old_distance},{"native_support_and_clearance",true},{"inside_native_use_radius",true},
                        {"eye_height",1.55},{"target_height",1.23},{"native_los_clear",false}};}
            }
            physical["cover_arrival_los"]={{"schema","native-cover-arrival-region-v1"},{"passed",true},{"accepted_radius_metres",use_radius},
                {"native_collider_count",colliders},{"wall_klein_north_upper_bound",max_wall_z},{"wall_fermi_north_upper_bound",wall_north},
                {"whole_arrival_ball_fermi_north_lower_bound",arrival_min_north},{"target_fermi_north",target_north},
                {"whole_arrival_ball_wall_separation_margin",arrival_min_north-wall_north},{"minimum_native_ray_height_bound",ray_height_lower_bound},
                {"native_los_rays_passed",native_rays},{"native_support_points_passed",supported_probes},
                {"legacy_admissible_arrival_probes",legacy_admissible},{"legacy_arrival_blocked_probes",legacy_blocked},{"first_legacy_blocked_native_witness",witness},
                {"scope","Static native wall/target and flat terrain admission; actual observed loss/reacquisition and committed damage remain required"}};
            checks.push_back({{"cover_whole_arrival_ball_wall_and_flat_terrain_proof",true},{"native_los_rays",native_rays}});
        }
        if(s.scenario==Scenario::CoverReacquire)admit(world->set_prop_enabled(wall,false),"cover_wall_initial_state_restore_failed");
        if(match){const auto view=match->view();admit(view.objectives.size()==admitted.at("sites").size(),"native_objective_count_differs");
            for(unsigned i=0;i<view.objectives.size();++i){admitted["sites"][i]["native_point"]=native_point(view.objectives[i].point);admitted["sites"][i]["owner"]=view.objectives[i].owner;}}
        else admitted["exit"]["native_point"]=native_point(goal);
        const double initial_distance=terrain->space().dist(world->inspect(trainee)->position,goal);
        if(s.scenario==Scenario::MountLong)admit(initial_distance>34.,"long_trip_actual_distance_not_above34m");
        if(s.scenario==Scenario::MountNear)admit(initial_distance<9.,"near_trip_actual_distance_not_below9m");
        if(s.scenario==Scenario::NavigationRaw||s.scenario==Scenario::NavigationRoute)admit(initial_distance<29.,"navigation_actual_distance_not_below29m");
        physical["admitted_geometry_fnv1a64"]=hex(hash_text(physical.at("schema").get<std::string>()+":"+physical.at("admitted").dump()));
        physical["admission"]={{"passed",true},{"checks",checks},{"initial_goal_distance_metres",initial_distance},
            {"solvability_qualified",false},{"note","Physical admission/bounds are not a teacher-solvability proof; inspect episode committed outcomes"}};
        // PackMatch owns its damage observer; do not replace a mode's callback.
        if(!match)world->observe_actor_damage([this](const ActorDamage &event){
            if(event.victim==trainee)incoming_damage+=event.applied;
            if(event.attacker!=trainee.ref)return;
            if(event.victim==enemy){hostile_damage+=event.applied;++damage_events;if(!first_damage_tick)first_damage_tick=static_cast<unsigned>(world->stats().ticks);
                if(reacquired&&world->stats().ticks>=reacquired_tick)damage_after_reacquire+=event.applied;}
            else if(event.victim!=trainee)collateral_damage+=event.applied;
        });
    }
    void step() {
        if(spec.scenario==Scenario::CoverReacquire&&world->stats().ticks==physical.at("requested").at("cover_enable_tick").get<unsigned>())
            require(world->set_prop_enabled(wall,true),"Microarena LOS wall enable failed");
        world->step();if(match){match->advance();
            for(const auto &event:match->notifications()) {
                if(event.team==0) {
                    defended_events+=event.kind=="defended";
                    captured_events+=event.kind=="captured";
                    if(event.kind=="defended"&&!first_defense_tick)first_defense_tick=static_cast<unsigned>(world->stats().ticks);
                } else if(event.team==1) {
                    opposing_assaults+=event.kind=="assaulted";
                    if(event.kind=="channel_interrupted") {
                        ++opposing_interruptions;
                        if(!first_interruption_tick)first_interruption_tick=static_cast<unsigned>(world->stats().ticks);
                    }
                }
            }
            if(!all_capture_tick&&captured_events&&capture_success())all_capture_tick=static_cast<unsigned>(world->stats().ticks);}
        if(!first_heal_tick&&world->factions()[0].healing>0)first_heal_tick=static_cast<unsigned>(world->stats().ticks);
    }
    bool capture_success()const {
        if(!match)return false;
        const auto view=match->view();
        return !view.objectives.empty()&&std::ranges::all_of(view.objectives,[](const auto &o){return o.owner==0;});
    }
};

constexpr unsigned scene_state=ai::AutoStateBegin+static_cast<unsigned>(AutonomousKind::Exit)+1;
bool actionable_site(const std::array<float,ai::autonomous_object_values> &row) {
    return row[ai::AutoPresent]>0&&row[ai::AutoGoalEligible]>0&&row[ai::AutoStateBegin+static_cast<unsigned>(AutonomousKind::Site)]>0&&
        row[scene_state+1]>0&&(row[ai::AutoRelation]<=0||row[scene_state+2]>0);
}
bool public_exit(const std::array<float,ai::autonomous_object_values> &row) {
    return row[ai::AutoPresent]>0&&row[ai::AutoGoalEligible]>0&&row[ai::AutoStateBegin+static_cast<unsigned>(AutonomousKind::Exit)]>0&&row[scene_state+9]>0;
}
unsigned committed_exit(const ai::AutonomousObservation &o) {
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)
        if(public_exit(o.objects[i])&&o.typed.objects[i].valid&&o.typed.objects[i].current_goal&&o.objects[i][ai::AutoDistance]>1.25f)return i;
    return ai::autonomous_none;
}
OracleContext context(const ai::AutonomousObservation &o) {
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(actionable_site(o.objects[i]))return OracleContext::Site;
    // A visible pixel at a corner does not cancel an already-selected public
    // route. Honor the observed retained Exit until its arrival region. There
    // is no scenario, future target position or privileged LOS query here.
    if(committed_exit(o)<ai::autonomous_none)return OracleContext::Exit;
    const bool heal=static_cast<unsigned>(o.self[ai::AutoAbilityBegin+26])==static_cast<unsigned>(WeaponStyle::Staff)&&
        (o.weapon_mask&(1U<<static_cast<unsigned>(ai::Intent::Heal)));
    for(unsigned i=0;i<ai::autonomous_actor_rows;++i){const auto &row=o.objects[i];
        if(row[ai::AutoPresent]>0&&row[ai::AutoVisible]>0&&row[ai::AutoFocusEligible]>0&&
           (row[ai::AutoRelation]<0||(heal&&row[ai::AutoRelation]>0&&row[ai::AutoHealthFraction]<.8f)))return OracleContext::Combat;}
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(public_exit(o.objects[i]))return OracleContext::Exit;
    return OracleContext::None;
}
ai::AutonomousAction navigate(const ai::AutonomousObservation &o) {
    const auto &self=o.self;
    ai::AutonomousAction action;
    const unsigned committed=committed_exit(o);
    unsigned goal=ai::autonomous_none;double best=std::numeric_limits<double>::max();
    auto best_rank=std::tuple{3U,2U,best};
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i) {
        const auto &row=o.objects[i];
        const bool site=actionable_site(row);if(!site&&!public_exit(row))continue;
        const bool contested=row[scene_state+2]>0;
        const auto rank=std::tuple{site?0U:i==committed?1U:2U,contested?0U:1U,double(row[ai::AutoDistance])};
        if(rank<best_rank){best_rank=rank;goal=i;}
    }
    action.goal_index=goal;
    if(goal==ai::autonomous_none)return action;
    const auto &row=o.objects[goal];
    best=row[ai::AutoDistance];
    const float yaw=std::atan2(row[ai::AutoRight],row[ai::AutoForward]);
    const float rate=std::max(0.f,self[ai::AutoLookRateLimit])*.8f;
    action.look={std::clamp(yaw*3.f,-rate,rate),std::clamp(-self[ai::AutoPitch]*3.f,-rate,rate)};
    if(self[ai::AutoMountCasting]>0){action.look={};return action;}
    if(self[ai::AutoMounted]>0&&best<3.5){press(action,o,ai::AutoDismount);return action;}
    if(self[ai::AutoMounted]==0&&best>30&&self[ai::AutoMountAvailable]>0&&(o.trigger_mask&(1U<<ai::AutoMount))) {
        if(std::hypot(self[ai::AutoVelocityForward],self[ai::AutoVelocityRight])<.03f)press(action,o,ai::AutoMount);
        action.look={};return action;
    }
    if(best<1.25) {
        action.look={};action.focus_index=goal;press(action,o,ai::AutoUse);return action;
    }
    press(action,o,ai::AutoFollowRoute);
    return action;
}

ai::AutonomousAction teacher(const ai::AutonomousObservation &o,const Scene &scene) {
    if(context(o)==OracleContext::Combat) {
        const auto *body=scene.world->inspect(scene.trainee);
        const auto &unit=scene.catalog.units.at(body->base);
        const auto &attack=scene.catalog.attacks.at(unit.attack);
        return autonomous_demonstration(o,scene.terrain->space(),body->position,attack,AutonomousExercise::Combat);
    }
    auto action=navigate(o);
    // Raw routing is an explicitly diagnostic arm, excluded from TRAIN publication.
    if(scene.spec.scenario==Scenario::NavigationRaw&&action.goal_index<ai::autonomous_none&&
       !(action.triggers&((1U<<ai::AutoMount)|(1U<<ai::AutoDismount)|(1U<<ai::AutoUse)))&&o.self[ai::AutoMountCasting]<=0) {
        action.triggers&=~(1U<<ai::AutoFollowRoute);
        const auto &row=o.objects[action.goal_index];
        const float yaw=std::atan2(row[ai::AutoRight],row[ai::AutoForward]);
        const auto &self=o.self;
        // Only current local geometry and the public goal enter this detour.
        double angle=yaw;double chosen=1e9;
        for(unsigned d=0;d<8;++d) {
            if(self[ai::AutoTerrainBegin+16+2*d+1]<=0)continue;
            const double candidate=d*std::numbers::pi/4.;
            const double error=std::abs(std::remainder(candidate-yaw,2*std::numbers::pi));
            if(error<chosen){chosen=error;angle=candidate;}
        }
        if(chosen<1e8)action.move={float(.8*std::cos(angle)),float(.8*std::sin(angle))};
    }
    return action;
}

class Bridge final:public ai::Compute {
public:
    Scene *scene=nullptr;ai::Learner *learner=nullptr;Mode mode=Mode::Teacher;Policy policy;
    ai::TypedControlOptions control_options{};
    bool field_active=false;
    ai::field::Requests queries{};
    bool field_policy() const override { return field_active; }
    std::span<const ai::field::Requests> field_requests() const override {
        if (!field_active) return {};
        return {&queries, 1};
    }
    const AnnotationOptions *annotation=nullptr;std::vector<AnnotatedFrame> *annotated=nullptr;
    Json takeover_witness=nullptr;
    std::vector<Frame> frames;
    unsigned goal_age=ai::autonomous_goal_period;
    std::array<unsigned,ai::typed_requests> eligible{},positive{};
    std::array<unsigned,ai::typed_requests> model_positive{},true_positive{},false_positive{},false_negative{};
    std::array<std::array<unsigned,ai::typed_requests>,8> eligible_by_phase{},positive_by_phase{};
    std::array<double,4> control_latent_squared_error{};
    std::array<unsigned,4> positive_controls{},negative_controls{};
    std::array<unsigned,8> weapon_phases{};
    std::array<unsigned,4> oracle_context_frames{};
    std::vector<double> incoming_memory_max_abs;
    std::vector<std::uint64_t> prior_native_goal_ids;
    using TraceKey=std::tuple<unsigned,unsigned,unsigned,bool,bool,unsigned,std::uint32_t,std::uint64_t,std::uint64_t>;
    std::optional<TraceKey> cover_trace_key;
    Json cover_trace_rows=Json::array();unsigned cover_trace_omitted=0;
    unsigned goal_frames=0,focus_frames=0,hidden_frames=0,visible_frames=0;
    double continuity_error=0,initial_memory_max_abs=0,outgoing_memory_max_abs=0;
    bool pending=false;
    ai::AutonomousOutput output{};ai::AutonomousMemory expected{};
    void reset(Scene &next,Mode next_mode,Policy next_policy,const AnnotationOptions *options=nullptr,std::vector<AnnotatedFrame> *records=nullptr) {
        require(!pending,"Cannot reset a microarena bridge with inference pending");
        scene=&next;mode=next_mode;policy=std::move(next_policy);frames.clear();incoming_memory_max_abs.clear();prior_native_goal_ids.clear();
        annotation=options;annotated=records;takeover_witness=nullptr;
        cover_trace_key.reset();cover_trace_rows=Json::array();cover_trace_omitted=0;
        goal_age=ai::autonomous_goal_period;eligible={};positive={};model_positive={};
        true_positive={};false_positive={};false_negative={};eligible_by_phase={};positive_by_phase={};
        control_latent_squared_error={};positive_controls={};negative_controls={};weapon_phases={};oracle_context_frames={};
        goal_frames=focus_frames=hidden_frames=visible_frames=0;continuity_error=initial_memory_max_abs=outgoing_memory_max_abs=0;expected={};output={};
    }
    bool external_typed_inference_only_supported()const override{return true;}
    std::string_view device()const override{return mode==Mode::Teacher?"Microarena observation-only native teacher; GPU unused":"Microarena external Frozen policy callback";}
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>)override{return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>)override{return ai::Poll::Failed;}
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>)override{throw std::runtime_error("Microarena attempted legacy training");}
    ai::Poll read_training(ai::Weights &)override{return ai::Poll::Failed;}
    bool submit_autonomous_training(std::span<const float>,const ai::AutonomousSequence &,unsigned,std::uint64_t)override{throw std::runtime_error("Microarena attempted weight update");}
    bool submit_autonomous_training_batch(std::span<const float>,std::span<const ai::AutonomousSequence>,unsigned,std::uint64_t)override{throw std::runtime_error("Microarena attempted batch update");}
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> inputs)override {
        require(!banks.empty()&&banks[0].externally_backed&&!banks[0].models&&!banks[0].expanded,"Microarena requires explicit external empty bank descriptor");
        require(scene&&learner&&!pending&&inputs.size()==1,"Unexpected microarena inference batch");
        const auto &input=inputs.front();const auto &o=input.observation;
        const unsigned oracle_context=static_cast<unsigned>(context(o));++oracle_context_frames[oracle_context];
        require(input.model==scene->spec.role,"Microarena role/bank mismatch");
        double memory_max=0;for(float x:input.memory)memory_max=std::max(memory_max,double(std::abs(x)));
        incoming_memory_max_abs.push_back(memory_max);
        if(frames.empty())for(float x:input.memory)initial_memory_max_abs=std::max(initial_memory_max_abs,double(std::abs(x)));
        for(unsigned i=0;i<expected.size();++i)continuity_error=std::max(continuity_error,double(std::abs(input.memory[i]-expected[i])));
        require(continuity_error==0,"Microarena native recurrence discontinuity");
        bool visible=false;
        for(unsigned i=0;i<ai::autonomous_actor_rows;++i)visible|=o.objects[i][ai::AutoPresent]>0&&o.objects[i][ai::AutoVisible]>0&&o.objects[i][ai::AutoRelation]<0;
        if(visible){++visible_frames;if(scene->lost){scene->reacquired=true;if(!scene->reacquired_tick)scene->reacquired_tick=static_cast<unsigned>(scene->world->stats().ticks);}scene->ever_seen=true;}
        else {++hidden_frames;scene->lost|=scene->ever_seen;}
        unsigned retained=ai::autonomous_none;std::uint64_t prior_goal=0;
        if(const auto *last=learner->last_choice(scene->trainee.ref);last&&last->autonomous)prior_goal=last->autonomous->goal_id;
        prior_native_goal_ids.push_back(prior_goal);
        for(unsigned i=0;prior_goal&&i<ai::autonomous_objects;++i)
            if(o.objects[i][ai::AutoPresent]>0&&o.objects[i][ai::AutoGoalEligible]>0&&o.typed.objects[i].identity==prior_goal)retained=i;
        const bool choose=goal_age>=ai::autonomous_goal_period||(prior_goal&&retained==ai::autonomous_none);
        if(choose)goal_age=0;++goal_age;
        auto action=teacher(o,*scene);
        if(!choose)action.goal_index=retained;
        Frame r{};r.episode=scene->spec.episode;r.decision=static_cast<unsigned>(frames.size());
        r.tick=static_cast<unsigned>(scene->world->stats().ticks);r.seed=scene->spec.seed;r.role=scene->spec.role;
        r.scenario=static_cast<unsigned>(scene->spec.scenario);r.layout=scene->spec.layout;r.split=scene->spec.split;r.observation=o;
        // Persistent Frame labels retain the original Native radial-latent space.
        ai::typed_teaching_behavior(o,action,choose,r.label,{});validate_frame(r);frames.push_back(r);
        const auto mask=ai::typed_request_mask(o);
        for(unsigned i=0;i<ai::typed_requests;++i)if(mask&(1U<<i)){++eligible[i];positive[i]+=(r.label.semantic_requests&(1U<<i))!=0;}
        for(unsigned i=0;i<4;++i){positive_controls[i]+=r.label.controls[i]>.01f;negative_controls[i]+=r.label.controls[i]<-.01f;}
        const unsigned phase=static_cast<unsigned>(std::max(0.f,o.self[ai::AutoAbilityBegin+25]));if(phase<weapon_phases.size())++weapon_phases[phase];
        if(scene->spec.scenario==Scenario::CoverReacquire){const auto &stats=scene->world->stats();const auto held_exit=committed_exit(o);
            const TraceKey key{oracle_context,held_exit,r.label.goal,visible,scene->arrived,phase,r.label.semantic_requests,stats.shots,stats.radiance_shots};
            if(!cover_trace_key||key!=*cover_trace_key||r.decision%10==0){
                if(cover_trace_rows.size()<128)cover_trace_rows.push_back(Json::array({r.decision,r.tick,oracle_context,held_exit,r.label.goal,r.label.goal_active,
                    held_exit<ai::autonomous_none?Json(o.objects[held_exit][ai::AutoDistance]):Json(nullptr),visible,scene->arrived,phase,mask,
                    r.label.semantic_requests,o.typed.self.accepted,stats.shots,stats.radiance_shots,stats.projectile_magic_missed,scene->damage_after_reacquire}));
                else ++cover_trace_omitted;
            }
            cover_trace_key=key;
        }
        if(phase<8)for(unsigned i=0;i<ai::typed_requests;++i)if(mask&(1U<<i)){
            ++eligible_by_phase[phase][i];positive_by_phase[phase][i]+=(r.label.semantic_requests&(1U<<i))!=0;}
        goal_frames+=r.label.goal_active;focus_frames+=r.label.focus<ai::autonomous_none;
        const auto controller=annotation?annotation_controller(annotation->execution,r.decision):AnnotationController::FrozenLearner;
        if(annotation&&controller==AnnotationController::NativeTeacherWithShadowMemory&&takeover_witness.is_null()) {
            const auto &stats=scene->world->stats();
            takeover_witness={{"decision",r.decision},{"tick",r.tick},{"pilot_identity",scene->trainee.ref},
                {"prior_native_goal_id",prior_goal},{"goal_choose",choose},{"oracle_context",oracle_context},
                {"committed_exit_slot",committed_exit(o)},{"mounted",o.self[ai::AutoMounted]},
                {"mount_casting",o.self[ai::AutoMountCasting]},{"incoming_memory_fnv1a64",hex(annotation_digest<float>(input.memory))},
                {"native_shots",stats.shots},{"native_radiance_shots",stats.radiance_shots},
                {"hostile_applied_damage",scene->hostile_damage},{"damage_after_reacquisition",scene->damage_after_reacquire},
                {"effective_healing",scene->world->factions()[0].healing},{"arrival_accepted",scene->arrived},
                {"native_capture_events",scene->captured_events},{"native_defended_events",scene->defended_events}};
        }
        const auto teacher_output=[&](const ai::AutonomousMemory &memory) {
            output={};output.typed_clocked=true;output.memory=memory;
            output.heads[0]={r.label.controls[0],r.label.controls[1]};output.heads[1]={r.label.controls[2],r.label.controls[3]};
            if(control_options.body_idle_radius>0.f){const auto target=ai::retarget_typed_body_behavior(r.label,{},control_options);
                output.heads[1]={target.controls[2],target.controls[3]};}
            output.focus_logits.fill(-20);output.focus_logits[r.label.focus]=20;
            output.goal_logits.fill(-20);output.goal_logits[r.label.goal]=20;
            for(unsigned i=0;i<ai::typed_requests;++i)output.request_logits[i]=(r.label.semantic_requests&(1U<<i))?20.f:-20.f;
        };
        ai::AutonomousOutput shadow_output{};const ai::AutonomousOutput *prediction=&output;
        if(mode==Mode::Teacher)teacher_output(input.memory);
        else {require(bool(policy),"Frozen microarena needs an external policy callback");output=policy(input);require(output.typed_clocked,"Microarena Frozen policy returned an incompatible output");
            // Shadow inference runs once on every actual input, including the
            // teacher suffix. Its memory advances; its action heads do not act.
            if(annotation&&controller==AnnotationController::NativeTeacherWithShadowMemory){
                shadow_output=output;prediction=&shadow_output;
                for(const auto &head:output.heads)require(std::isfinite(head.real())&&std::isfinite(head.imag()),"Nonfinite shadow policy head");
                for(float x:output.focus_logits)require(std::isfinite(x),"Nonfinite shadow focus output");
                for(float x:output.goal_logits)require(std::isfinite(x),"Nonfinite shadow goal output");
                for(float x:output.request_logits)require(std::isfinite(x),"Nonfinite shadow request output");
                const auto memory=output.memory;teacher_output(memory);}}
        for(const auto &head:output.heads)require(std::isfinite(head.real())&&std::isfinite(head.imag()),"Nonfinite microarena policy head");
        for(float x:output.memory){require(std::isfinite(x),"Nonfinite microarena policy memory");outgoing_memory_max_abs=std::max(outgoing_memory_max_abs,double(std::abs(x)));}
        for(float x:output.focus_logits)require(std::isfinite(x),"Nonfinite microarena focus output");
        for(float x:output.goal_logits)require(std::isfinite(x),"Nonfinite microarena goal output");
        for(unsigned i=0;i<ai::typed_requests;++i){require(std::isfinite(output.request_logits[i]),"Nonfinite microarena request output");
            if(mask&(1U<<i)){const bool wanted=(r.label.semantic_requests&(1U<<i))!=0,predicted=prediction->request_logits[i]>0;
                model_positive[i]+=predicted;true_positive[i]+=predicted&&wanted;false_positive[i]+=predicted&&!wanted;false_negative[i]+=!predicted&&wanted;}}
        const std::array controls{prediction->heads[0].real(),prediction->heads[0].imag(),prediction->heads[1].real(),prediction->heads[1].imag()};
        if(control_options.body_idle_radius==0.f) {
            for(unsigned i=0;i<4;++i)control_latent_squared_error[i]+=std::pow(double(controls[i]-r.label.controls[i]),2);
        }else {const auto target=ai::retarget_typed_body_behavior(r.label,{},control_options);
            for(unsigned i=0;i<4;++i)control_latent_squared_error[i]+=std::pow(double(controls[i]-target.controls[i]),2);}
        if(annotation){require(annotated,"Missing annotation records");AnnotatedFrame record{};record.frame=r;record.controller=controller;
            record.teacher_action_executed=controller==AnnotationController::NativeTeacherWithShadowMemory;
            record.incoming_memory_fnv1a64=annotation_digest<float>(input.memory);record.outgoing_memory_fnv1a64=annotation_digest<float>(output.memory);
            annotated->push_back(record);}
        expected=output.memory;pending=true;return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> outputs)override {
        if(!pending||outputs.size()!=1)return ai::Poll::Failed;outputs.front()=output;pending=false;return ai::Poll::Ready;
    }
};

void write_new(const std::filesystem::path &path,std::span<const std::byte> bytes) {
#ifdef _WIN32
    auto *file=_wfopen(path.c_str(),L"wbx");
#else
    auto *file=std::fopen(path.c_str(),"wbx");
#endif
    require(file!=nullptr,"Microarena output already exists or exclusive creation failed");
    const bool ok=std::fwrite(bytes.data(),1,bytes.size(),file)==bytes.size();
    const int closed=std::fclose(file);require(ok&&closed==0,"Microarena output write failed; preserve partial file");
}
}

std::string_view name(Scenario s){const auto i=static_cast<unsigned>(s);require(i<names.size(),"Unknown microarena scenario");return names[i];}
AdmissionError::AdmissionError(nlohmann::json report):std::runtime_error(report.dump()),diagnostics(std::move(report)){}
Scenario scenario(std::string_view text){for(unsigned i=0;i<names.size();++i)if(text==names[i])return static_cast<Scenario>(i);throw std::invalid_argument("Unknown microarena scenario");}
std::string_view name(Split s){switch(s){case Split::Train:return "train";case Split::Selection:return "selection";case Split::FinalHoldout:return "final-holdout";}throw std::invalid_argument("Unknown microarena split");}
void validate(const Spec &s) {
    require(s.role<ai::classes&&s.role!=4,"Microarena requires one of six humanoid roles");
    require(static_cast<unsigned>(s.scenario)<names.size()&&static_cast<unsigned>(s.split)<=2,"Unknown microarena scenario/split");
    require(s.horizon_seconds>=8&&s.horizon_seconds<=60,"Microarena horizon must be8..60seconds");
    require(s.layout<12&&s.layout/4==static_cast<unsigned>(s.split),"Layout family must match split:train0..3 selection4..7 final8..11");
    require((s.seed>>30)==static_cast<unsigned>(s.split),"Seed namespace must match split:top2bits00/01/10");
}
void validate_frame(const Frame &f) {
    Spec s{f.role,f.seed,f.split,static_cast<Scenario>(f.scenario),f.layout,f.episode,8};validate(s);
    require(f.label.focus<=ai::autonomous_none&&f.label.goal<=ai::autonomous_none&&f.label.goal_active<=1&&
            (f.label.semantic_requests>>ai::typed_requests)==0&&std::isfinite(f.label.value)&&std::isfinite(f.label.log_probability),"Invalid microarena action label");
    require(f.tick<=1800&&f.decision<600,"Microarena frame exceeds episode horizon bound");
    for(float x:f.observation.self)require(std::isfinite(x),"Nonfinite microarena self observation");
    for(const auto &row:f.observation.objects)for(float x:row)require(std::isfinite(x),"Nonfinite microarena object observation");
    for(float x:f.label.controls)require(std::isfinite(x),"Nonfinite microarena control label");
    require((f.label.semantic_requests&~ai::typed_request_mask(f.observation))==0,"Label requests an unavailable action");
    require(ai::valid_typed_native_observation(f.observation,f.role),"Invalid microarena observation, pilot class or object identity");
    require(ai::valid_typed_behavior(f.observation,f.label),"Microarena label selects an ineligible object");
}
std::uint64_t digest(std::span<const Frame> records){std::uint64_t h=14695981039346656037ULL;for(auto b:std::as_bytes(records)){h^=std::to_integer<unsigned char>(b);h*=1099511628211ULL;}return h;}
ai::AutonomousAction navigation_demonstration(const ai::AutonomousObservation &o){return navigate(o);}
OracleContext observable_context(const ai::AutonomousObservation &o){return context(o);}
Json physical_recipe(const Spec &s){validate(s);return make_recipe(s);}
AnnotationController annotation_controller(AnnotationExecution execution,unsigned decision) {
    require(execution==AnnotationExecution::Learner||execution==AnnotationExecution::TakeoverAfter32,"Unknown annotation execution mode");
    return execution==AnnotationExecution::TakeoverAfter32&&decision>=32?AnnotationController::NativeTeacherWithShadowMemory:AnnotationController::FrozenLearner;
}
namespace {
bool sha256_text(const Json &value){if(!value.is_string())return false;const auto text=value.get<std::string>();
    return text.size()==64&&std::all_of(text.begin(),text.end(),[](unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});}
void annotation_pin(const Json &pin){require(pin.is_object()&&pin.contains("path")&&pin.at("path").is_string()&&!pin.at("path").get<std::string>().empty()&&
    pin.contains("sha256")&&sha256_text(pin.at("sha256")),"Annotation provenance requires an explicit path/SHA256 pin");}
}
void validate_annotation_options(const Spec &spec,const AnnotationOptions &options) {
    validate(spec);require(spec.split==Split::Train&&spec.scenario!=Scenario::NavigationRaw,"Annotations require TRAIN; raw navigation remains diagnostic-only and unpublishable");
    require(options.purpose==AnnotationPurpose::TrainingAugmentation||options.purpose==AnnotationPurpose::RecoveryDiagnostic,"Unknown annotation purpose");
    annotation_controller(options.execution,0);
    require(options.execution!=AnnotationExecution::TakeoverAfter32||options.purpose==AnnotationPurpose::RecoveryDiagnostic,
            "Mixed teacher takeover is recovery-diagnostic only, never training augmentation");
    const auto &p=options.provenance;require(p.is_object()&&p.contains("round")&&p.at("round").is_number_integer()&&
        p.at("round").get<std::int64_t>()>=0&&p.at("round").get<std::uint64_t>()<=1024,"Annotation provenance requires bounded nonnegative round");
    const auto &source=p.at("source_policy");annotation_pin(source.at("weights"));annotation_pin(source.at("runtime"));
    require(source.contains("graph_identity")&&!source.at("graph_identity").empty()&&source.contains("route_identity")&&!source.at("route_identity").empty(),
            "Annotation provenance requires graph and inference-route identity");
    annotation_pin(p.at("seed_registry"));annotation_pin(p.at("disjoint_train_seed_audit"));
    require(p.at("disjoint_train_seed_audit").at("passed")==true,"Annotation seeds require passed disjointness audit");
    const auto &proof=p.at("ordinary_teacher_qualification");annotation_pin(proof);const auto &c=proof.at("case");
    require(c.at("passed")==true&&c.at("role_index")==spec.role&&c.at("seed")==spec.seed&&c.at("layout")==spec.layout&&
            c.at("scenario")==name(spec.scenario)&&c.at("oracle_revision")==oracle_revision&&
            c.at("horizon_seconds")==spec.horizon_seconds&&c.at("frames")==spec.horizon_seconds*10&&c.at("ticks")==spec.horizon_seconds*30&&
            c.at("requested_geometry_fnv1a64")==make_recipe(spec).at("requested_geometry_fnv1a64")&&
            c.at("admitted_geometry_fnv1a64").is_string()&&!c.at("admitted_geometry_fnv1a64").get<std::string>().empty(),
            "Annotation needs exact passed ordinary Teacher case/recipe/oracle identity");
}

struct Session::Impl {
    std::filesystem::path assets;
    Bridge *bridge=nullptr;
    std::unique_ptr<ai::Learner> learner;
    bool healthy=true;
    unsigned episode_index=0;
    double initialization_seconds=0;
    explicit Impl(const std::filesystem::path &path,ai::TypedControlOptions controls):assets(path) {
        ai::validate_typed_control_options(controls);
        const auto begin=std::chrono::steady_clock::now();
        auto compute=std::make_unique<Bridge>();bridge=compute.get();
        bridge->control_options=controls;
        ai::LearnerOptions learner_options;learner_options.weights=ai::WeightSet::AutonomousTypedClocked;
        learner_options.external_typed_inference_only=true;learner_options.typed_controls=controls;
        learner=std::make_unique<ai::Learner>(ai::load_profiles(assets/"core/combat_ai.lua"),
            std::filesystem::path{},std::move(compute),learner_options);
        bridge->learner=learner.get();
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        // A Frozen snapshot is created once, not on every fresh World identity.
        learner->configure_factions(modes,true);
        initialization_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
    }
};
Session::Session(const std::filesystem::path &assets,ai::TypedControlOptions controls):impl_(std::make_unique<Impl>(assets,controls)){}
Session::~Session()=default;
Episode run_episode(const std::filesystem::path &assets,const Spec &spec,Mode mode,Policy policy,ai::TypedControlOptions controls) {
    validate(spec);require(mode==Mode::Teacher||bool(policy),"Frozen microarena requires a policy");
    Session session(assets,controls);return session.run(spec,mode,std::move(policy));
}
Episode Session::run(const Spec &spec,Mode mode,Policy policy) {
    return run_impl(spec,mode,std::move(policy),nullptr,nullptr);
}
Episode Session::run_field(const Spec &spec,FieldPolicy policy) {
    auto &bridge=*impl_->bridge;
    require(bool(policy) && !bridge.field_active && !bridge.scene,"Expected an idle Field microarena");
    struct Scope {
        Bridge &bridge;
        ~Scope(){bridge.field_active=false;bridge.queries={};}
    } scope{bridge};
    bridge.field_active=true;
    auto result=run(spec,Mode::Frozen,[&](const ai::AutonomousInput &input){
        bridge.queries={};
        return policy(input,bridge.queries);
    });
    result.metrics["field_feedback"]=true;
    return result;
}
AnnotatedEpisode Session::collect_annotated(const Spec &spec,Policy policy,const AnnotationOptions &options) {
    validate_annotation_options(spec,options);
    require(bool(policy)&&bool(options.verify_provenance)&&options.verify_provenance(options.provenance),
            "Annotated collection requires caller-verified immutable source and qualification/seed pins");
    AnnotatedEpisode result;result.execution=options.execution;result.purpose=options.purpose;result.provenance=options.provenance;
    result.episode=run_impl(spec,Mode::Frozen,std::move(policy),&options,&result.records);
    require(result.episode.metrics.at("physical_recipe").at("admitted_geometry_fnv1a64")==
            options.provenance.at("ordinary_teacher_qualification").at("case").at("admitted_geometry_fnv1a64"),
            "Annotated native admitted geometry differs from ordinary Teacher qualification");
    return result;
}
Episode Session::run_impl(const Spec &spec,Mode mode,Policy policy,const AnnotationOptions *annotation,std::vector<AnnotatedFrame> *annotated) {
    validate(spec);require(mode==Mode::Teacher||bool(policy),"Frozen microarena requires a policy");
    auto &state=*impl_;require(state.healthy,"Microarena session failed its previous boundary; discard it");
    auto &learner=*state.learner;auto *bridge=state.bridge;
    require(mode!=Mode::Teacher||bridge->control_options.body_idle_radius==0.f,"Ordinary Teacher collection uses the legacy radius0 motor contract");
    require(learner.settle()&&!bridge->pending&&!bridge->scene,"Microarena session is not at a drained episode boundary");
    learner.end_world();
    const auto setup_begin=std::chrono::steady_clock::now();
    Scene scene(state.assets,spec);bridge->reset(scene,mode,std::move(policy),annotation,annotated);
    std::size_t sampled_records=0;
    const auto capture_sampled_request=[&] {
        if(!annotation||sampled_records==annotated->size())return;
        auto &record=(*annotated)[sampled_records];const auto *choice=learner.last_choice(scene.trainee.ref);
        if(!choice||!choice->autonomous||choice->tick<record.frame.tick||
           (sampled_records&&choice->tick<=(*annotated)[sampled_records-1].native_choice_tick))return;
        require(choice->tick<=record.frame.tick+ai::decision_ticks,"Annotated choice exceeded normal native publication latency");
        record.sampled_request=*choice->autonomous;record.native_choice_tick=choice->tick;record.sampled_action_present=1;++sampled_records;
    };
    struct Boundary {
        ai::Learner &learner;Scene &scene;Bridge &bridge;bool &healthy;bool finished=false;
        std::function<void()> capture_request;
        void finish() {
            require(learner.settle()&&!bridge.pending,"Microarena inference failed to settle at episode boundary");
            capture_request();
            scene.world->attach_combat_ai(nullptr);learner.end_world();bridge.scene=nullptr;finished=true;
        }
        ~Boundary() {
            if(finished)return;healthy=false;
            try {learner.settle();scene.world->attach_combat_ai(nullptr);learner.end_world();}catch(...){}
            bridge.scene=nullptr;
        }
    } boundary{learner,scene,*bridge,state.healthy,false,capture_sampled_request};
    // Preserve the once-configured faction masks. Passing modes here would
    // create another all-class Frozen snapshot for this fresh World.
    scene.world->attach_combat_ai(&learner);
    const double setup_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-setup_begin).count();
    const auto rollout_begin=std::chrono::steady_clock::now();
    if(scene.teammate)scene.world->suspend_combat_ai(scene.teammate,true);
    if(scene.patient)scene.world->suspend_combat_ai(scene.patient,true);
    auto previous=scene.world->inspect(scene.trainee)->position;double travelled=0,mounted_metres=0;
    unsigned route_pressed=0,route_accepted=0,mount_pressed=0,moving_attack_ticks=0;bool saw_mount=false;
    for(unsigned tick=0;tick<spec.horizon_seconds*30;++tick) {
        scene.step();const auto *actor=scene.world->inspect(scene.trainee);if(!actor)break;
        capture_sampled_request();
        const double distance=scene.terrain->space().dist(previous,actor->position);travelled+=distance;
        if(actor->mount.riding()){mounted_metres+=distance;saw_mount=true;}previous=actor->position;
        if(const auto *choice=learner.last_choice(scene.trainee.ref);choice&&choice->autonomous&&choice->tick==scene.world->stats().ticks) {
            route_pressed+=choice->autonomous->pressed(ai::AutoFollowRoute);mount_pressed+=choice->autonomous->pressed(ai::AutoMount);
        }
        route_accepted+=(actor->autonomous_outcome.accepted_triggers&(1U<<ai::AutoFollowRoute))!=0;
        moving_attack_ticks+=distance>1e-5&&actor->weapon.phase!=WeaponPhase::Idle&&actor->weapon.phase!=WeaponPhase::Recover;
    }
    require(learner.training_updates()==0&&learner.stats().rejected_updates==0&&learner.stats().missed==0,"Microarena bridge trained or missed decisions");
    boundary.finish();
    const double rollout_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-rollout_begin).count();
    Episode episode;episode.spec=spec;episode.frames=std::move(bridge->frames);
    std::vector<std::string> failures;
    const auto *body=scene.world->inspect(scene.trainee);
    if(!body||!body->values.alive())failures.push_back("trainee_not_alive");
    if(episode.frames.size()!=spec.horizon_seconds*10)failures.push_back("incomplete_native_decision_cadence");
    if(captures(spec.scenario)){if(!scene.capture_success())failures.push_back("native_capture_missing");
        if(spec.scenario==Scenario::DefendPost&&!scene.defended_events)failures.push_back("native_defense_event_missing");}
    else if(spec.scenario==Scenario::FocusSupport) {
        if(spec.role==2){if(scene.world->factions()[0].healing<=0)failures.push_back("no_effective_ally_healing");}
        else if(scene.hostile_damage<=0)failures.push_back("no_committed_enemy_damage");
    } else if(spec.scenario==Scenario::CoverReacquire) {
        if(!scene.ever_seen||!scene.lost||!scene.reacquired)failures.push_back("missing_observed_LOS_loss_reacquisition");
        if(scene.damage_after_reacquire<=0)failures.push_back("no_committed_damage_after_reacquisition");
    } else if(!scene.arrived)failures.push_back("arrival_interaction_not_accepted");
    if(spec.scenario==Scenario::MountLong&&!saw_mount)failures.push_back("long_trip_mount_not_used");
    if(spec.scenario==Scenario::MountNear&&(saw_mount||mount_pressed))failures.push_back("short_trip_unnecessary_mount");
    if(spec.scenario==Scenario::NavigationRaw&&route_pressed)failures.push_back("raw_arm_requested_route_assistance");
    if(spec.scenario==Scenario::NavigationRoute&&!route_accepted)failures.push_back("route_assistance_not_admitted");
    const auto &stats=scene.world->stats();
    episode.metrics={{"schema","typed-microarena-episode-v1"},{"oracle_revision",oracle_revision},{"scenario",name(spec.scenario)},{"role_index",spec.role},
        {"seed",spec.seed},{"layout",spec.layout},{"layout_family",spec.layout/4},
        {"physical_recipe",scene.physical},
        {"split",name(spec.split)},{"episode",spec.episode},
        {"frames",episode.frames.size()},{"ticks",stats.ticks},{"seconds",stats.ticks/30.},
        {"teacher_actions_executed",mode==Mode::Teacher},{"competency_qualification",mode==Mode::Frozen},
        {"accepted_training_updates",learner.training_updates()},{"rejected_training_updates",learner.stats().rejected_updates},
        {"missed_native_decisions",learner.stats().missed},{"passed",failures.empty()},{"failure_reasons",failures},
        {"physical",{{"pilot_identity",scene.trainee.ref},{"pilot_world_epoch",scene.trainee.ref>>32},
            {"learner_travel_metres",travelled},{"mounted_metres",mounted_metres},{"mount_used",saw_mount},
            {"arrival_accepted",scene.arrived},{"arrival_seconds",scene.arrival_tick?Json(scene.arrival_tick/30.):Json(nullptr)},
            {"arrival_native_position",scene.arrival_position?Json::array({scene.arrival_position->t,scene.arrival_position->x,scene.arrival_position->y,scene.arrival_position->z}):Json(nullptr)},
            {"arrival_enemy_native_los",scene.arrival_enemy_los?Json(*scene.arrival_enemy_los):Json(nullptr)},
            {"captured_all_required_sites",scene.capture_success()},{"hostile_applied_damage",scene.match?Json(nullptr):Json(scene.hostile_damage)},
            {"native_capture_events",scene.captured_events},{"native_defended_events",scene.defended_events},
            {"opposing_channel_interruptions",scene.opposing_interruptions},{"opposing_assaults",scene.opposing_assaults},
            {"first_opposing_interruption_seconds",scene.first_interruption_tick?Json(scene.first_interruption_tick/30.):Json(nullptr)},
            {"capture_seconds",scene.all_capture_tick?Json(scene.all_capture_tick/30.):Json(nullptr)},
            {"defense_seconds",scene.first_defense_tick?Json(scene.first_defense_tick/30.):Json(nullptr)},
            {"first_damage_seconds",scene.first_damage_tick?Json(scene.first_damage_tick/30.):Json(nullptr)},
            {"first_heal_seconds",scene.first_heal_tick?Json(scene.first_heal_tick/30.):Json(nullptr)},
            {"damage_events",scene.damage_events},{"damage_after_reacquisition",scene.damage_after_reacquire},
            {"effective_healing",scene.world->factions()[0].healing},{"collateral_applied_damage",scene.match?Json(nullptr):Json(scene.collateral_damage)},
            {"incoming_applied_damage",scene.match?Json(nullptr):Json(scene.incoming_damage)},{"moving_attack_ticks",moving_attack_ticks},
            {"survived",body&&body->values.alive()}}},
        {"requests",{{"route_pressed",route_pressed},{"route_accepted_ticks",route_accepted},{"mount_pressed",mount_pressed},
            {"native_paths",stats.paths},{"path_failures",stats.path_failures},{"route_slices",stats.route_slices},
            {"route_yields",stats.route_yields},{"route_completions",stats.route_completions}}},
        {"heads",{{"eligible_by_request",bridge->eligible},{"positive_labels_by_request",bridge->positive},
            {"oracle_context_order",{"none","actionable-site","eligible-visible-combat-or-heal","public-exit"}},{"oracle_context_frames",bridge->oracle_context_frames},
            {"positive_controls",bridge->positive_controls},{"negative_controls",bridge->negative_controls},
            {"goal_active_frames",bridge->goal_frames},{"focus_label_frames",bridge->focus_frames},{"weapon_phase_frames",bridge->weapon_phases},
            {"eligible_by_request_and_weapon_phase",bridge->eligible_by_phase},{"positive_by_request_and_weapon_phase",bridge->positive_by_phase},
            {"model_positive_by_request",bridge->model_positive},{"true_positive",bridge->true_positive},{"false_positive",bridge->false_positive},
            {"false_negative",bridge->false_negative},{"control_latent_squared_error",bridge->control_latent_squared_error}}},
        {"visibility",{{"visible_enemy_frames",bridge->visible_frames},{"no_visible_enemy_frames",bridge->hidden_frames},
            {"seen_then_lost",scene.lost},{"reacquired",scene.reacquired}}},
        {"recurrent_continuity_max_error",bridge->continuity_error},{"initial_incoming_memory_max_abs",bridge->initial_memory_max_abs},
        {"outgoing_memory_max_abs",bridge->outgoing_memory_max_abs},
        {"decision_context",{{"incoming_memory_max_abs",bridge->incoming_memory_max_abs},{"prior_native_goal_ids",bridge->prior_native_goal_ids}}},
        {"coverage",{{"configurable_targeter_volume",false},{"actual_battleground_loaded",false},{"class_ability_scenarios",false},
            {"enemy_fire",false},{"native_navigation",true},{"native_capture",bool(scene.match)},
            {"multiagent_defensive_allocation",false},{"native_defense_channel",spec.scenario==Scenario::DefendPost},{"capture_damage_tracking",false}}},
        {"limits",{"Teacher solvability is not NN competence","Generic per-source projectile-resolution precision is not available; no fabricated precision score",
            "Capture session retains its own damage observer; its combat damage fields are unmeasured","No specialist ability/live-fire/vehicle claim in this first fixture set"}}};
    episode.metrics["execution"]={{"session_episode_index",state.episode_index},{"learner_reused",state.episode_index>0},
        {"learner_initialization_seconds",state.initialization_seconds},{"world_setup_seconds",setup_seconds},{"rollout_and_boundary_seconds",rollout_seconds},
        {"production_weight_storage_unchanged",true},{"external_typed_inference_only",true},
        {"bridge_local_weight_floats",learner.local_weight_float_count()},
        {"frozen_snapshot_configured_once",false},{"frozen_factions_configured_once",true},
        {"learner_settled_at_boundary",true},{"pending_bridge_inference_at_boundary",bridge->pending}};
    if(bridge->control_options.body_idle_radius>0.f)episode.metrics["body_control_decoder"]={
        {"id","idle-shifted-radial-tanh-v1"},{"body_idle_radius",bridge->control_options.body_idle_radius},
        {"noise_before_decode","Learn-only Gaussian0.35; Frozen uses means"},{"stored_teacher_label_space","legacy-radial-tanh-v0"},
        {"body_MSE_target_space","temporary inverse of declared execution decoder"}};
    if(annotation) {
        require(annotated&&annotated->size()==episode.frames.size()&&episode.frames.size()==spec.horizon_seconds*10,
                "Annotated collection requires complete native cadence");
        for(const auto &r:*annotated)require(r.sampled_action_present,"Annotated request receipt missing");
        const bool mixed=annotation->execution==AnnotationExecution::TakeoverAfter32;
        episode.metrics["schema"]="typed-microarena-annotated-episode-v1";episode.metrics["competency_qualification"]=false;
        episode.metrics["purpose"]=annotation->purpose==AnnotationPurpose::TrainingAugmentation?"training-augmentation":"recovery-diagnostic";
        episode.metrics["label_provenance"]="observation-only-native-expert";
        episode.metrics["behavior_provenance"]=mixed?"learner-then-native-teacher-with-shadow-memory":"frozen-learner";
        episode.metrics["teacher_actions_executed_any"]=mixed;episode.metrics["teacher_actions_executed_all"]=false;
        if(mixed)episode.metrics.erase("teacher_actions_executed");else episode.metrics["teacher_actions_executed"]=false;
        episode.metrics["no_model_memory_labels"]=true;episode.metrics["reinforcement_rows"]=0;
        episode.metrics["annotation_admissible"]=true;
        episode.metrics["behavior_segments"]=Json::array({{{"first_decision",0},{"end_decision_exclusive",mixed?32U:unsigned(annotated->size())},
            {"controller","frozen-learner"},{"teacher_actions_executed",false}}});
        if(mixed)episode.metrics["behavior_segments"].push_back({{"first_decision",32},{"end_decision_exclusive",annotated->size()},
            {"controller","native-teacher-with-shadow-memory"},{"teacher_actions_executed",true}});
        unsigned sticky=0,sticky_visible=0,mounted=0;for(const auto &r:*annotated){const auto &o=r.frame.observation;
            const bool held=committed_exit(o)<ai::autonomous_none;sticky+=held;mounted+=o.self[ai::AutoMounted]>0||o.self[ai::AutoMountCasting]>0;
            bool combat=false;const bool heal=static_cast<unsigned>(o.self[ai::AutoAbilityBegin+26])==static_cast<unsigned>(WeaponStyle::Staff)&&
                (o.weapon_mask&(1U<<static_cast<unsigned>(ai::Intent::Heal)));
            for(unsigned i=0;i<ai::autonomous_actor_rows;++i){const auto &row=o.objects[i];combat|=row[ai::AutoPresent]>0&&row[ai::AutoVisible]>0&&
                row[ai::AutoFocusEligible]>0&&(row[ai::AutoRelation]<0||(heal&&row[ai::AutoRelation]>0&&row[ai::AutoHealthFraction]<.8f));}
            sticky_visible+=held&&combat&&context(o)==OracleContext::Exit;}
        episode.metrics["annotation_context"]={{"retained_exit_frames",sticky},{"mounted_or_casting_frames",mounted},
            {"retained_exit_priority_over_visible_combat_frames",sticky_visible},{"head_diagnostics","executing model or shadow-model predictions, compared with current expert labels"},
            {"oracle_unchanged",true},{"oracle_revision",oracle_revision},{"requested_action_receipts","post-sampling Learner choices; not native acceptance"}};
        if(mixed){require(!bridge->takeover_witness.is_null(),"Takeover boundary was not reached");const auto &before=bridge->takeover_witness;
            const double damage=scene.hostile_damage-before.at("hostile_applied_damage").get<double>();
            const double heal=scene.world->factions()[0].healing-before.at("effective_healing").get<double>();
            const double cover_damage=scene.damage_after_reacquire-before.at("damage_after_reacquisition").get<double>();
            const auto captures_after=scene.captured_events-before.at("native_capture_events").get<unsigned>();
            const auto defenses_after=scene.defended_events-before.at("native_defended_events").get<unsigned>();
            const bool arrived_after=scene.arrived&&!before.at("arrival_accepted").get<bool>();
            const bool effect=captures(spec.scenario)?(spec.scenario==Scenario::DefendPost?defenses_after>0:captures_after>0):
                spec.scenario==Scenario::FocusSupport?(spec.role==2?heal>0:damage>0):spec.scenario==Scenario::CoverReacquire?cover_damage>0:arrived_after;
            episode.metrics["recovery_diagnostic"]={{"boundary",before},{"shadow_memory_rule","one model forward on every actual observation; only model memory advances"},
                {"post_takeover_hostile_damage",damage},{"post_takeover_effective_healing",heal},{"post_takeover_damage_after_reacquisition",cover_damage},
                {"post_takeover_native_capture_events",captures_after},{"post_takeover_native_defended_events",defenses_after},
                {"post_takeover_new_arrival",arrived_after},{"post_takeover_required_effect",effect},
                {"same_world_recovery_passed",failures.empty()&&effect},{"not_policy_competence",true}};
        }
    }
    if(spec.scenario==Scenario::CoverReacquire)episode.metrics["cover_decision_trace"]={{"schema","typed-microarena-cover-decisions-v1"},
        {"columns",{"decision","tick","oracle_context","committed_exit_slot","label_goal_slot","goal_active","committed_exit_distance",
            "enemy_visible","arrival_accepted","weapon_phase","eligible_requests","label_requests","previous_native_accepted_requests",
            "native_world_shots","native_world_radiance_shots","native_world_magic_missed","damage_after_reacquisition"}},
        {"rows",bridge->cover_trace_rows},{"row_limit",128},{"omitted_event_rows",bridge->cover_trace_omitted},
        {"alignment","Observation/label before current command; accepted requests and native world counters describe previously committed steps"},
        {"native_world_final",{{"shots",stats.shots},{"radiance_shots",stats.radiance_shots},{"charged_shots",stats.charged_shots},
            {"magic_missed",stats.projectile_magic_missed},{"magic_expired",stats.projectile_magic_expired}}},
        {"limits","Diagnostic counter/phase/goal trace only; native world counters are not invented projectile precision"}};
    ++state.episode_index;
    return episode;
}

void write_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,std::span<const Episode> episodes) {
    namespace fs=std::filesystem;
    require(!episodes.empty()&&episodes.size()<=96,"Microarena corpus requires1..96episodes");
    require(binary.extension()==".bin"&&metadata.extension()==".json"&&fs::absolute(binary).parent_path()==fs::absolute(metadata).parent_path(),"Corpus binary/JSON must be siblings");
    require(!fs::exists(binary)&&!fs::exists(metadata),"Preserve existing microarena corpus");
    std::vector<Frame> frames;Json rows=Json::array();std::set<std::tuple<unsigned,unsigned,unsigned,unsigned>> identities;
    for(const auto &episode:episodes) {
        require(episode.metrics.value("schema",std::string{})!="typed-microarena-annotated-episode-v1"&&
                !episode.metrics.contains("label_provenance"),"Annotated episodes require their distinct corpus writer");
        validate(episode.spec);require(!episode.frames.empty(),"Empty microarena episode");
        require(episode.spec.split!=Split::Train||episode.spec.scenario!=Scenario::NavigationRaw,
                "NavigationRaw is diagnostic-only until route permission is an observable native capability; TRAIN publication refused");
        if(episode.spec.split==Split::Train){
            require(episode.metrics.value("teacher_actions_executed",false),"Ordinary TRAIN publication requires executed Teacher provenance");
            require(episode.metrics.value("passed",false),"Failed TRAIN teacher fixture cannot become a published training corpus");}
        require(identities.emplace(episode.spec.role,static_cast<unsigned>(episode.spec.scenario),episode.spec.seed,episode.spec.layout).second,"Duplicate microarena episode identity");
        const auto offset=frames.size();unsigned decision=0;std::uint32_t previous_tick=0;
        for(const auto &frame:episode.frames){validate_frame(frame);
            require(frame.episode==episode.spec.episode&&frame.seed==episode.spec.seed&&frame.role==episode.spec.role&&
                frame.split==episode.spec.split&&frame.scenario==static_cast<unsigned>(episode.spec.scenario)&&frame.layout==episode.spec.layout&&
                frame.decision==decision&&(!decision||frame.tick==previous_tick+3),"Episode metadata/frame alignment mismatch");
            ++decision;previous_tick=frame.tick;frames.push_back(frame);}
        rows.push_back({{"offset",offset},{"count",episode.frames.size()},{"metrics",episode.metrics}});
    }
    require(frames.size()<=32768,"Microarena corpus exceeds bounded frame count");
    Header header;header.frame_count=static_cast<unsigned>(frames.size());header.episode_count=static_cast<unsigned>(episodes.size());header.frames_fnv1a64=digest(frames);
    fs::create_directories(fs::absolute(binary).parent_path());
    std::vector<std::byte> bytes(sizeof(Header)+frames.size()*sizeof(Frame));
    const auto head=std::as_bytes(std::span(&header,1)),payload=std::as_bytes(std::span(frames));
    std::copy(head.begin(),head.end(),bytes.begin());std::copy(payload.begin(),payload.end(),bytes.begin()+sizeof(Header));write_new(binary,bytes);
    Json manifest={{"schema","typed-microarena-corpus-v1"},{"binary",fs::absolute(binary).string()},
        {"version",header.version},{"typed_schema",header.typed_schema},{"header_bytes",sizeof(Header)},{"frame_bytes",sizeof(Frame)},
        {"observation_bytes",sizeof(ai::AutonomousObservation)},{"label_bytes",sizeof(ai::AutonomousBehavior)},
        {"frame_count",frames.size()},{"episode_count",episodes.size()},{"frames_fnv1a64",hex(header.frames_fnv1a64)},
        {"episodes",rows},{"split_order",{"train","selection","final-holdout"}},{"no_model_memory_labels",true},
        {"notes",{"Preserve episode boundaries and native goal_active cadence","Only train frames may update weights or fit heads; final holdout never enters search",
                  "Independent SHA256 identity must be pinned by the orchestration layer"}}};
    const auto text=manifest.dump(2)+"\n";write_new(metadata,std::as_bytes(std::span(text.data(),text.size())));
}
std::vector<Frame> read_corpus(const std::filesystem::path &binary,bool allow_final_holdout) {
    std::ifstream stream(binary,std::ios::binary);Header header{},expected{};
    require(bool(stream.read(reinterpret_cast<char*>(&header),sizeof(header))),"Missing microarena header");
    require(header.magic==expected.magic&&header.version==1&&header.typed_schema==expected.typed_schema&&
        header.header_bytes==sizeof(Header)&&header.frame_bytes==sizeof(Frame)&&header.observation_bytes==sizeof(ai::AutonomousObservation)&&
        header.label_bytes==sizeof(ai::AutonomousBehavior)&&header.frame_count>0&&header.frame_count<=32768&&
        header.episode_count>0&&header.episode_count<=96,"Microarena corpus ABI/bounds mismatch");
    require(std::filesystem::file_size(binary)==sizeof(Header)+std::uint64_t(header.frame_count)*sizeof(Frame),"Microarena corpus byte length mismatch");
    std::vector<Frame> frames(header.frame_count);require(bool(stream.read(reinterpret_cast<char*>(frames.data()),frames.size()*sizeof(Frame))),"Truncated microarena frames");
    require(digest(frames)==header.frames_fnv1a64,"Microarena corpus FNV mismatch");
    std::set<std::tuple<unsigned,unsigned,unsigned,unsigned,unsigned,unsigned>> episode_ids;
    for(unsigned i=0;i<frames.size();++i){const auto &f=frames[i];validate_frame(f);
        require(allow_final_holdout||f.split!=Split::FinalHoldout,"Final holdout is excluded from ordinary corpus reads");
        if(!f.decision)require(episode_ids.emplace(f.episode,f.seed,f.role,f.scenario,f.layout,static_cast<unsigned>(f.split)).second,"Repeated microarena episode boundary");
        if(f.decision)require(i&&f.episode==frames[i-1].episode&&f.seed==frames[i-1].seed&&f.role==frames[i-1].role&&
            f.scenario==frames[i-1].scenario&&f.split==frames[i-1].split&&f.layout==frames[i-1].layout&&
            f.decision==frames[i-1].decision+1&&f.tick==frames[i-1].tick+3,"Microarena episode continuity mismatch");
    }
    require(episode_ids.size()==header.episode_count,"Microarena episode-count/header mismatch");
    return frames;
}
namespace {
std::string annotation_execution_name(AnnotationExecution e){return e==AnnotationExecution::Learner?"learner":"takeover-after32";}
std::string annotation_purpose_name(AnnotationPurpose p){return p==AnnotationPurpose::TrainingAugmentation?"training-augmentation":"recovery-diagnostic";}
Json annotation_segments(AnnotationExecution execution,unsigned count){const bool mixed=execution==AnnotationExecution::TakeoverAfter32;
    Json result=Json::array({{{"first_decision",0},{"end_decision_exclusive",mixed?32U:count},{"controller","frozen-learner"},{"teacher_actions_executed",false}}});
    if(mixed)result.push_back({{"first_decision",32},{"end_decision_exclusive",count},{"controller","native-teacher-with-shadow-memory"},{"teacher_actions_executed",true}});
    return result;
}
// The expert target and the actual command can legitimately differ. Check
// the command against the submitted observation and the previous goal.
bool valid_sampled_request(const AnnotatedFrame &record,std::uint64_t prior_goal) {
    const auto &a=record.sampled_request;
    const auto &o=record.frame.observation;
    if(!ai::typed_pointer_eligible(o,a.focus_index,false) || !ai::typed_pointer_eligible(o,a.goal_index,true))
        return false;
    const auto id=[&](unsigned i){return i<ai::autonomous_objects?o.typed.objects[i].identity:0;};
    const auto usable=[&](unsigned i){return i<ai::autonomous_objects && o.objects[i][ai::AutoUseEligible]>0;};
    const auto use=usable(a.focus_index)?a.focus_id:usable(a.goal_index)?a.goal_id:0;
    const auto limit=std::max(0.f,o.self[ai::AutoLookRateLimit]);
    return a.focus_id==id(a.focus_index) && a.goal_id==id(a.goal_index) && a.use_id==use &&
        a.goal_changed==(a.goal_id!=prior_goal) && a.weapon==0 &&
        a.triggers==(a.semantic_requests&((1U<<ai::autonomous_triggers)-1)) &&
        !(a.semantic_requests&~ai::typed_request_mask(o)) &&
        std::abs(a.look.real())<=limit && std::abs(a.look.imag())<=limit &&
        std::hypot(double(a.move.real()),double(a.move.imag()))<=1.+1.e-6;
}
void validate_annotated_episode(const AnnotatedEpisode &e){
    AnnotationOptions options;options.execution=e.execution;options.purpose=e.purpose;options.provenance=e.provenance;
    validate_annotation_options(e.episode.spec,options);
    const auto &m=e.episode.metrics;const bool mixed=e.execution==AnnotationExecution::TakeoverAfter32;
    require(m.at("schema")=="typed-microarena-annotated-episode-v1"&&m.at("competency_qualification")==false&&
        m.at("label_provenance")=="observation-only-native-expert"&&m.at("annotation_admissible")==true&&
        m.at("purpose")==annotation_purpose_name(e.purpose)&&m.at("oracle_revision")==oracle_revision&&
        m.at("accepted_training_updates")==0&&m.at("rejected_training_updates")==0&&m.at("missed_native_decisions")==0&&
        m.at("recurrent_continuity_max_error")==0&&m.at("initial_incoming_memory_max_abs")==0&&m.at("reinforcement_rows")==0&&
        m.at("no_model_memory_labels")==true,"Invalid annotation provenance, execution counters or continuity");
    require(e.records.size()==e.episode.spec.horizon_seconds*10&&e.records.size()==e.episode.frames.size(),"Annotation requires complete episode cadence");
    require(m.at("behavior_segments")==annotation_segments(e.execution,unsigned(e.records.size())),"Annotation controller segments differ");
    require(m.at("teacher_actions_executed_any")==mixed&&m.at("teacher_actions_executed_all")==false,"Annotation aggregate execution provenance differs");
    if(mixed)require(!m.contains("teacher_actions_executed")&&m.at("behavior_provenance")=="learner-then-native-teacher-with-shadow-memory"&&
        m.contains("recovery_diagnostic")&&m.at("recovery_diagnostic").at("boundary").at("decision")==32,"Mixed recovery provenance differs");
    else require(m.at("teacher_actions_executed")==false&&m.at("behavior_provenance")=="frozen-learner","Learner annotations claim teacher actions");
    require(m.at("physical_recipe").at("requested_geometry_fnv1a64")==make_recipe(e.episode.spec).at("requested_geometry_fnv1a64")&&
        m.at("physical_recipe").at("admitted_geometry_fnv1a64")==e.provenance.at("ordinary_teacher_qualification").at("case").at("admitted_geometry_fnv1a64")&&
        m.at("physical_recipe").at("admission").at("passed")==true,"Annotation physical recipe/admission differs");
    for(unsigned i=0;i<e.records.size();++i){const auto &r=e.records[i];const auto &f=r.frame;validate_frame(f);
        const auto &s=e.episode.spec;
        require(f.role==s.role&&f.seed==s.seed&&f.scenario==static_cast<unsigned>(s.scenario)&&f.layout==s.layout&&f.split==s.split&&
            f.episode==s.episode&&f.decision==i&&(!i||f.tick==e.records[i-1].frame.tick+3),"Annotated frame identity/cadence differs");
        require(r.controller==annotation_controller(e.execution,i)&&r.teacher_action_executed==unsigned(r.controller==AnnotationController::NativeTeacherWithShadowMemory)&&
            r.sampled_action_present==1&&r.native_choice_tick>=f.tick&&r.native_choice_tick<=f.tick+ai::decision_ticks&&
            (!i||r.native_choice_tick>e.records[i-1].native_choice_tick),"Annotated controller or sampled request alignment differs");
        require(!i||r.incoming_memory_fnv1a64==e.records[i-1].outgoing_memory_fnv1a64,"Annotated recurrent memory digest chain differs");
        if(!i){const ai::AutonomousMemory zero{};require(r.incoming_memory_fnv1a64==annotation_digest<float>(zero),"Annotated initial memory digest is not zero memory");}
        require(valid_sampled_request(r,i?e.records[i-1].sampled_request.goal_id:0),"Invalid annotated sampled request");
    }
}
}
void write_annotated_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,std::span<const AnnotatedEpisode> episodes){
    namespace fs=std::filesystem;
    require(!episodes.empty()&&episodes.size()<=96,"Annotated corpus requires1..96episodes");
    require(binary.extension()==".bin"&&metadata.extension()==".json"&&fs::absolute(binary).parent_path()==fs::absolute(metadata).parent_path(),"Annotated binary/JSON must be siblings");
    require(!fs::exists(binary)&&!fs::exists(metadata),"Preserve existing annotated corpus");
    std::vector<AnnotatedFrame> records;Json rows=Json::array();std::set<std::tuple<unsigned,unsigned,unsigned,unsigned>> identities;
    for(const auto &e:episodes){validate_annotated_episode(e);const auto &s=e.episode.spec;
        require(identities.emplace(s.role,static_cast<unsigned>(s.scenario),s.seed,s.layout).second,"Duplicate annotated episode identity");
        const auto offset=records.size();records.insert(records.end(),e.records.begin(),e.records.end());
        rows.push_back({{"offset",offset},{"count",e.records.size()},{"execution",annotation_execution_name(e.execution)},{"purpose",annotation_purpose_name(e.purpose)},
            {"spec",{{"role",s.role},{"seed",s.seed},{"scenario",name(s.scenario)},{"layout",s.layout},{"episode",s.episode},{"split","train"},{"horizon_seconds",s.horizon_seconds}}},
            {"provenance",e.provenance},{"metrics",e.episode.metrics}});
    }
    // Canonicalize the formerly implicit alignment gap after copying records.
    // Do not alter caller-owned episodes or any observation/action/memory field.
    for(auto &record:records)record.wire_reserved=0;
    require(records.size()<=32768,"Annotated corpus exceeds32768frame bound");AnnotatedHeader header;
    header.frame_count=unsigned(records.size());header.episode_count=unsigned(episodes.size());header.payload_fnv1a64=annotation_digest<AnnotatedFrame>(records);
    const Json manifest={{"schema","typed-microarena-annotated-corpus-v1"},{"binary_filename",binary.filename().string()},
        {"version",header.version},{"typed_schema",header.typed_schema},{"header_bytes",sizeof(AnnotatedHeader)},{"frame_bytes",sizeof(AnnotatedFrame)},
        {"frame_count",records.size()},{"episode_count",episodes.size()},{"payload_fnv1a64",hex(header.payload_fnv1a64)},
        {"wire_reserved_contract",annotation_wire_reserved_contract},
        {"no_model_memory_labels",true},{"competency_qualification",false},{"episodes",rows},
        {"action_receipt_semantics","Actual post-sampling Learner requested commands; acceptance is not implied"},
        {"mixed_training_supported",false},{"requires_external_sha256_pins",true}};
    const auto text=manifest.dump(2)+"\n";header.metadata_fnv1a64=hash_text(text);
    fs::create_directories(fs::absolute(binary).parent_path());std::vector<std::byte> bytes(sizeof(header)+records.size()*sizeof(AnnotatedFrame));
    const auto head=std::as_bytes(std::span(&header,1)),payload=std::as_bytes(std::span(records));
    std::copy(head.begin(),head.end(),bytes.begin());std::copy(payload.begin(),payload.end(),bytes.begin()+sizeof(header));
    write_new(binary,bytes);write_new(metadata,std::as_bytes(std::span(text.data(),text.size())));
}
AnnotatedCorpus read_annotated_corpus(const std::filesystem::path &binary,const std::filesystem::path &metadata,const AnnotationReadPins &pins){
    namespace fs=std::filesystem;
    require(pins.purpose==AnnotationPurpose::TrainingAugmentation||pins.purpose==AnnotationPurpose::RecoveryDiagnostic,"Unknown annotated reader purpose");
    require(sha256_text(pins.binary_sha256)&&sha256_text(pins.metadata_sha256)&&bool(pins.verify_file)&&bool(pins.verify_provenance)&&
        pins.expected_identity.is_object()&&!pins.expected_identity.empty(),"Annotated reader requires SHA256/verifier and expected provenance identity");
    require(pins.verify_file(binary,pins.binary_sha256)&&pins.verify_file(metadata,pins.metadata_sha256),"Annotated input SHA256 pins rejected");
    require(fs::absolute(binary).parent_path()==fs::absolute(metadata).parent_path()&&fs::file_size(metadata)<=16*1024*1024,"Annotated sidecar bounds/path differ");
    std::ifstream sidecar(metadata,std::ios::binary);require(bool(sidecar),"Missing annotated metadata");
    const std::string text((std::istreambuf_iterator<char>(sidecar)),{});
    AnnotatedCorpus result;result.manifest=Json::parse(text);const auto &m=result.manifest;
    std::ifstream stream(binary,std::ios::binary);AnnotatedHeader h{},expected{};
    require(bool(stream.read(reinterpret_cast<char*>(&h),sizeof(h))),"Missing annotated header");
    require(h.magic==expected.magic&&h.version==1&&h.typed_schema==ai::typed_schema_version&&h.header_bytes==sizeof(h)&&h.frame_bytes==sizeof(AnnotatedFrame)&&
        h.observation_bytes==sizeof(ai::AutonomousObservation)&&h.label_bytes==sizeof(ai::AutonomousBehavior)&&h.frame_count>0&&h.frame_count<=32768&&
        h.episode_count>0&&h.episode_count<=96,"Annotated ABI/bounds mismatch");
    require(hash_text(text)==h.metadata_fnv1a64,"Annotated metadata identity mismatch");
    require(m.at("schema")=="typed-microarena-annotated-corpus-v1"&&m.at("binary_filename")==binary.filename().string()&&
        m.at("version")==h.version&&m.at("typed_schema")==h.typed_schema&&m.at("header_bytes")==sizeof(h)&&m.at("frame_bytes")==sizeof(AnnotatedFrame)&&
        m.at("frame_count")==h.frame_count&&m.at("episode_count")==h.episode_count&&m.at("payload_fnv1a64")==hex(h.payload_fnv1a64)&&
        m.at("no_model_memory_labels")==true&&m.at("competency_qualification")==false&&m.at("mixed_training_supported")==false&&
        m.at("requires_external_sha256_pins")==true&&m.at("episodes").is_array()&&m.at("episodes").size()==h.episode_count,"Annotated manifest/header identity differs");
    require(fs::file_size(binary)==sizeof(h)+std::uint64_t(h.frame_count)*sizeof(AnnotatedFrame),"Annotated byte length mismatch");
    result.records.resize(h.frame_count);require(bool(stream.read(reinterpret_cast<char*>(result.records.data()),result.records.size()*sizeof(AnnotatedFrame))),"Truncated annotated payload");
    require(annotation_digest<AnnotatedFrame>(result.records)==h.payload_fnv1a64,"Annotated payload FNV mismatch");
    if(m.contains("wire_reserved_contract")) {
        require(m.at("wire_reserved_contract")==annotation_wire_reserved_contract,"Unknown annotation reserved-word contract");
        for(const auto &record:result.records)require(record.wire_reserved==0,"Nonzero canonical annotation reserved word");
    }
    std::set<std::tuple<unsigned,unsigned,unsigned,unsigned>> identities;std::size_t offset=0;
    for(const auto &row:m.at("episodes")){
        const auto count=row.at("count").get<unsigned>();require(row.at("offset")==offset&&count>0&&count<=h.frame_count-offset,"Annotated episode segmentation differs");
        AnnotatedEpisode e;const auto &s=row.at("spec");require(s.at("split")=="train","Annotated reader rejects nonTRAIN identity");
        e.episode.spec={s.at("role").get<unsigned>(),s.at("seed").get<std::uint32_t>(),Split::Train,scenario(s.at("scenario").get<std::string>()),
            s.at("layout").get<unsigned>(),s.at("episode").get<unsigned>(),s.at("horizon_seconds").get<unsigned>()};
        const auto execution=row.at("execution").get<std::string>(),purpose=row.at("purpose").get<std::string>();
        require(execution=="learner"||execution=="takeover-after32","Unknown annotated execution");
        require(purpose=="training-augmentation"||purpose=="recovery-diagnostic","Unknown annotated purpose");
        e.execution=execution=="learner"?AnnotationExecution::Learner:AnnotationExecution::TakeoverAfter32;
        e.purpose=purpose=="training-augmentation"?AnnotationPurpose::TrainingAugmentation:AnnotationPurpose::RecoveryDiagnostic;
        require(pins.purpose==AnnotationPurpose::RecoveryDiagnostic||(e.purpose==AnnotationPurpose::TrainingAugmentation&&e.execution==AnnotationExecution::Learner),
            "Training reader rejects diagnostic/mixed annotation episodes");
        e.provenance=row.at("provenance");e.episode.metrics=row.at("metrics");
        for(auto it=pins.expected_identity.begin();it!=pins.expected_identity.end();++it)
            require(e.provenance.contains(it.key())&&e.provenance.at(it.key())==it.value(),"Annotated provenance differs from expected identity");
        require(pins.verify_provenance(e.provenance),"Annotated provenance pins rejected by caller");
        e.records.assign(result.records.begin()+offset,result.records.begin()+offset+count);
        for(const auto &r:e.records)e.episode.frames.push_back(r.frame);
        validate_annotated_episode(e);const auto &spec=e.episode.spec;
        require(identities.emplace(spec.role,static_cast<unsigned>(spec.scenario),spec.seed,spec.layout).second,"Duplicate annotated corpus episode identity");
        offset+=count;result.episodes.push_back(std::move(e));
    }
    require(offset==h.frame_count,"Annotated episode coverage differs");
    require(pins.verify_file(binary,pins.binary_sha256)&&pins.verify_file(metadata,pins.metadata_sha256),"Annotated files changed while reading pinned inputs");
    return result;
}
}
