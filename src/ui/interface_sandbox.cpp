#include "ui/interface_sandbox.hpp"
#include "ui/interface_actor.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/ref_id.hpp"
#include "ui/atlas_coordinates.hpp"
#include "app/runtime.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace curved {
using Json=nlohmann::json;
SandboxPresentation draw_content_sandbox(UiState &ui,World &world,CameraRig &camera,Settings &settings,Input &input,AppRuntime &runtime,Json frame,
    const std::function<void(const Json &)> &atlas) {
    SandboxPresentation result;const auto &terrain=world.terrain();const auto &space=terrain.space();const auto &catalog=world.catalog();
    if(ui.maps && !runtime.content_ui().widget_output("sandbox").value("maps",false)){ui.map_curvature=settings.curvature;ui.map_seed=settings.seed;}
    const auto observe=[&] {
        auto value=frame;value["capabilities"]=Json::array({"sandbox.toggle","sandbox.camera","sandbox.speed","sandbox.visit","sandbox.select","sandbox.pan","sandbox.maps","sandbox.curvature","sandbox.seed","sandbox.map"});
        value["arena"]=world.arena_match()!=nullptr;value["drill"]=world.combat_drill()!=nullptr;value["character"]=ui.character_mode(world);
        value["spectating"]=bool(ui.spectated);value["paused"]=ui.paused;value["council"]=ui.council;value["inspector"]=ui.inspector;
        value["maps"]=ui.maps;value["atlas"]=ui.atlas;value["first_person"]=world.possessed()?camera.first_person:settings.character_first_person;value["free"]=camera.free;
        value["noclip"]=world.player_noclip();value["possessed"]=bool(world.possessed());value["respawning"]=world.player_respawning();
        value["respawn"]=world.respawn_remaining();value["time"]=world.time();value["speed"]=settings.speed;value["test_speed"]=settings.ai_test_speed;
        value["message"]=ui.message;value["map_name"]=terrain.recipe().name;value["geometry"]=h3::geometry_name(space.geometry());
        value["flat"]=space.flat();value["radius"]=space.radius();value["seed"]=terrain.seed();value["scenery"]=terrain.recipe().generate_scenery;
        value["waystations"]=!terrain.frontier_sites().empty();value["actor"]=nullptr;value["spectated_actor"]=nullptr;
        value["lives"]=world.arena_match()?world.arena_match()->player_lives():ArenaRules::unlimited;
        if(const auto *actor=world.inspect(world.possessed()))value["actor"]=observe_actor_presentation(world,*actor);
        if(const auto *actor=world.inspect(ui.spectated))value["spectated_actor"]=observe_actor_presentation(world,*actor);
        value["home"]=terrain.recipe().generate_scenery?"the castle exterior":"your deployment area";
        for(const auto &site:world.outposts())if(site.building->handle==world.player_deployment())value["home"]=site.name;
        value["bindings"]=Json::object();
        for(const auto &[name,action]:std::initializer_list<std::pair<const char *,Action>>{{"menu",Action::Menu},{"council",Action::Council},{"atlas",Action::Atlas},{"pause",Action::Pause},{"camera",Action::FirstPerson},{"possess",Action::Possess},{"maps",Action::Maps},{"diplomacy",Action::Diplomacy},{"inspect",Action::Inspect},{"help",Action::Help},{"focus",Action::Focus},{"overview",Action::Overview},{"freecam",Action::Freecam},{"fast",Action::FastForward},{"secondary",Action::Secondary}})
            value["bindings"][name]=input.binding(action)==SDL_SCANCODE_UNKNOWN?"":SDL_GetScancodeName(input.binding(action));
        value["teams"]=Json::array();
        for(unsigned team=0;team<world.faction_count();++team) {
            const auto &faction=catalog.factions[team];const auto &stats=world.factions()[team];
            value["teams"].push_back({{"id",team},{"label",faction.short_name},{"name",faction.name},{"color",faction.color},{"kills",stats.kills},{"alive",stats.alive}});
        }
        value["keeps"]=Json::array();for(const auto &keep:world.fortresses())value["keeps"].push_back({{"team",keep.faction},{"ruined",keep.ruined}});
        value["sites"]=Json::array();for(bool occupied:{true,false})for(const auto &site:world.outposts())if(site.building->enabled && (site.owner>=0)==occupied)
            value["sites"].push_back({{"id",format_ref_id(site.building->handle.ref)},{"name",site.name},{"owner",site.owner},{"defenders",site.defenders},{"under_attack",site.under_attack},{"selected",ui.selected==site.building->handle}});
        value["map_seed"]=ui.map_seed;value["curvature"]=ui.map_curvature.slider_position();value["curvature_default"]=ui.map_curvature.mode==CurvatureMode::MapDefault;
        const auto geometry=ui.map_curvature.for_map(MapRecipe{});value["curvature_label"]=geometry_label(geometry.geometry,geometry.radius);
        value["maps_list"]=Json::array();for(unsigned i=0;i<catalog.maps.size();++i)value["maps_list"].push_back({{"id",i},{"name",catalog.maps[i].name},{"description",catalog.maps[i].description}});
        const auto detail=ui.character_mode(world)?ui.player_target:ui.selected;value["object"]=nullptr;
        if(const auto object=world.object(detail);object && detail!=ui.spectated && !ui.council && !ui.inspector) {
            auto item=Json{{"id",format_ref_id(detail.ref)},{"name",object->name},{"faction",object->faction},{"health",object->health},{"max_health",object->max_health},{"actor",nullptr},{"can_spectate",spectatable_actor(world,detail)!=nullptr}};
            if(const auto *actor=world.inspect(detail)) {
                const auto &unit=catalog.units.at(actor->base);const auto &attack=catalog.attacks.at(unit.attack);const bool heals=attack.mode==AttackMode::Heal;
                item["animal"]=unit.animal.has_value();item["actor"]={{"pools",observe_actor_pool_rows(*actor)},{"armor",armor_types[static_cast<unsigned>(actor->armor)]},{"state",state_name(actor->state)},
                    {"morale",actor->values.morale},{"heals",heals},{"damage_type",damage_types[static_cast<unsigned>(attack.damage_type)]},
                    {"damage",attack.damage*actor->values.effective(heals?Value::HealMultiplier:Value::DamageMultiplier)},{"range",attack.reach(actor->values)},
                    {"speed",actor->values.effective(Value::MoveSpeed)},{"cooldown",actor->cooldown}};
            } else item["animal"]=false;
            value["object"]=std::move(item);
        }
        return value;
    };
    interface_ui::ImmediateServices services;services.canvases["atlas"]=atlas;
    runtime.content_ui().widgets("sandbox","sandbox",observe,[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();const auto command=request.value("command",std::string{});
        if(type=="sandbox.toggle") {
            if(command=="menu")ui.menu=true;
            else if(command=="council"){ui.council=!ui.council;ui.inspector=false;}
            else if(command=="inspector"){ui.inspector=!ui.inspector;ui.council=false;}
            else if(command=="atlas")ui.atlas=!ui.atlas;
            else if(command=="maps"){ui.maps=true;ui.map_curvature=settings.curvature;ui.map_seed=settings.seed;}
            else if(command=="diplomacy")ui.diplomacy=true;
            else if(command=="help")ui.help=true;
            else if(command=="pause")ui.paused=!ui.paused;
            else throw std::runtime_error("Unavailable sandbox control");
        } else if(type=="sandbox.camera") {
            if(command=="first-person" && (world.possessed() || ui.spectated)) {
                if(world.possessed()){camera.toggle_first_person();settings.character_first_person=camera.first_person;}
                else settings.character_first_person=!settings.character_first_person;result.requests.save=true;
            } else if(command=="stop-spectating")ui.spectated={};
            else if(command=="possess")toggle_possession(ui,world,camera);
            else if(command=="focus")focus_battle(world,camera);
            else if(command=="watch"){ui.fallen=false;focus_battle(world,camera);}
            else if(command=="overview"){world.release();camera.overview(terrain.surface(h3::origin()),space);}
            else if(command=="free"){world.release();camera.toggle_free(space,frame.at("aspect").get<double>());}
            else throw std::runtime_error("Unavailable camera control");
        } else if(type=="sandbox.speed") {
            const auto speed=request.at("value").get<double>();const bool drill=world.combat_drill()!=nullptr;
            const std::array allowed{.5,1.,2.,4.,8.,12.,16.,ai_test_max_speed};
            if(!std::isfinite(speed) || std::find(allowed.begin(),allowed.begin()+(drill?8:4),speed)==allowed.begin()+(drill?8:4))throw std::runtime_error("Invalid simulation speed");
            (drill?settings.ai_test_speed:settings.speed)=speed;result.requests.save=true;
        } else if(type=="sandbox.visit") {
            const auto &team=request.at("team");if(!team.is_number_integer() || team<0 || team>=world.faction_count())throw std::runtime_error("Unavailable faction");
            world.release();camera.focus(world.fortresses()[team.get<unsigned>()].position,40);
        } else if(type=="sandbox.select") {
            RefId ref;if(!parse_ref_id(request.at("id").get<std::string>(),ref))throw std::runtime_error("Invalid native reference");
            const auto handle=world.resolve_object(ref);const auto object=world.object(handle);if(!object)throw std::runtime_error("Object is no longer live");
            const auto detail=ui.character_mode(world)?ui.player_target:ui.selected;
            if(command=="site") {
                if(world.possessed() || ui.spectated || world.player_respawning() || std::none_of(world.outposts().begin(),world.outposts().end(),[&](const auto &site){return site.building->enabled && site.building->handle==handle;}))throw std::runtime_error("This map selection is unavailable");
                ui.selected=handle;camera.focus(object->position,28);ui.atlas=false;
            } else {
                if(handle!=detail || handle==ui.spectated || ui.council || ui.inspector)throw std::runtime_error("Selection changed");
                if(command=="inspect")ui.inspector=true;
                else if(command=="center" && !ui.character_mode(world)){ui.spectated={};camera.focus(object->position,std::max(18.,object->radius*3));}
                else if(command=="spectate" && spectatable_actor(world,handle)){ui.spectated=handle;ui.fallen=false;}
                else if(command=="follow" && world.inspect(handle) && !ui.character_mode(world)){ui.spectated={};camera.follow=true;camera.free=false;}
                else throw std::runtime_error("Unavailable object control");
            }
        } else if(type=="sandbox.pan") {
            if(ui.character_mode(world) || ui.spectated)throw std::runtime_error("Atlas panning is unavailable");
            const auto x=request.at("x").get<double>(),y=request.at("y").get<double>();
            if(!std::isfinite(x) || !std::isfinite(y) || x<0 || x>1 || y<0 || y>1)throw std::runtime_error("Invalid atlas point");
            const auto chart=north_up_atlas_coordinates({(x-.5)/.46,(y-.5)/.46});const auto target=terrain.overview_point(chart[0],chart[1]);
            camera.free=camera.follow=false;if(camera.first_person)camera.toggle_first_person();camera.collision_distance=1000;camera.track(space,target);
        } else if(type=="sandbox.maps")ui.maps=false;
        else if(type=="sandbox.curvature") {
            if(!ui.maps)throw std::runtime_error("Map editing is unavailable");
            if(request.value("reset",false))ui.map_curvature={};else {
                const auto &value=request.at("value");if(!value.is_number_integer() || value<-WorldCurvature::slider_steps || value>WorldCurvature::slider_steps)throw std::runtime_error("Invalid curvature");ui.map_curvature.set_slider_position(value.get<int>());
            }
        } else if(type=="sandbox.seed") {
            const auto &value=request.at("value");if(!ui.maps || !value.is_number_integer() || value<1 || value>99999999)throw std::runtime_error("Invalid map seed");ui.map_seed=value.get<int>();
        } else if(type=="sandbox.map") {
            const auto &value=request.at("map");if(!ui.maps || !value.is_number_integer() || value<0 || value>=catalog.maps.size())throw std::runtime_error("Unavailable battlefield");
            settings.curvature=ui.map_curvature;result.requests.seed=ui.map_seed;result.requests.rebuild=true;result.requests.map=value.get<int>();ui.maps=false;
        } else throw std::runtime_error("Unknown sandbox request");
        return Json{{"accepted",true}};
    },services);
    result.output=runtime.content_ui().widget_output("sandbox");result.top=result.output.value("top",0.f);result.side_width=result.output.value("side_width",0.f);return result;
}
}
