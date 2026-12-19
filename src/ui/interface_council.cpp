#include "ui/interface_council.hpp"
#include "ui/interface_teams.hpp"
#include "ui/interface_models.hpp"
#include "ui/interface_settings.hpp"
#include "ui/content_interface.hpp"
#include "app/runtime.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace curved {
using Json=nlohmann::json;
UiRequests draw_content_council(UiState &ui,World &world,Audio &audio,Settings &settings,Input &input,AppRuntime &runtime,float top) {
    UiRequests result;std::vector<std::string> classes;
    for(const auto &[id,unit]:world.catalog().units)if(unit.spawn && (unit.menu || unit.reinforce))classes.push_back(id);
    const bool arena=world.arena_match()!=nullptr;const bool teams=arena || combat_ai::sandbox_map(world.terrain().recipe().id);
    const bool can_pause=arena || world.terrain().recipe().id==arena_session_id;
    const auto choices=[&] {
        std::vector<const UnitDef *> available;
        for(const auto &[id,unit]:world.catalog().units)if(unit.discover && unit.menu && unit.spawn && world.spawn_class_allowed(ui.spawn_faction,id))available.push_back(&unit);
        return available;
    };
    const auto observe=[&] {
        auto value=observe_interface_settings(settings,input,runtime);value.update(observe_interface_models(runtime.combat_models,settings.combat_ai_model));
        value["capabilities"]=Json::array({"council.close","council.world","council.spawn-team","council.spawn-class","council.deploy","council.restart","council.rebind","council.cancel-bind","council.recommended","settings.apply","teams.update","model.select"});
        value["top"]=top;value["arena"]=arena;value["has_teams"]=teams;value["teams"]=observe_interface_teams(settings,world,world.faction_count(),classes,can_pause);
        value["population"]=world.population_per_team()?Json(*world.population_per_team()):Json();value["population_max"]=world.max_population_per_team();
        value["reinforce_rate"]=world.reinforce_rate;value["combat"]=world.combat;value["weather"]=static_cast<int>(settings.weather);
        value["spawn_faction"]=ui.spawn_faction;value["spawn_teams"]=Json::array();value["spawn_classes"]=Json::array();
        for(unsigned team=0;team<world.faction_count();++team)value["spawn_teams"].push_back({{"id",team},{"label",world.catalog().factions[team].name}});
        const auto available=choices();value["spawn_class"]="";
        for(const auto *unit:available)value["spawn_classes"].push_back({{"id",unit->id},{"label",unit->name}});
        if(!available.empty())value["spawn_class"]=available[std::clamp(ui.spawn_unit,0,static_cast<int>(available.size())-1)]->id;
        value["pending_binding"]=input.pending_action()?Json(static_cast<unsigned>(*input.pending_action())):Json();
        const auto &stats=audio.stats();value["audio"]={{"device",stats.device},{"voices",stats.voices},{"peak",stats.peak_voices},{"error",stats.error},
            {"music_title",stats.music.title},{"music_error",stats.music.error}};
        value["fullscreen_available"]=runtime.can_set_fullscreen();return value;
    };
    runtime.content_ui().widgets("war-council","council",observe,[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        const auto integer=[&](const char *field,int min,int max) {
            const auto &value=request.at(field);if(!value.is_number_integer() || value<min || value>max)throw std::runtime_error("Invalid council choice");return value.get<int>();
        };
        if(type=="council.close")ui.council=false;
        else if(type=="settings.apply"){apply_interface_settings(request.at("values"),settings,runtime);result.save=true;}
        else if(type=="teams.update") {
            if(!teams)throw std::runtime_error("Team policy editing is unavailable");
            const auto changed=apply_interface_teams(request,settings,world,runtime.combat_models,world.faction_count(),classes,can_pause);
            result.combat_ai_changed=changed.combat;result.spawn_roster_changed=changed.spawn;result.spawn_pauses=changed.pauses;result.save=true;
        } else if(type=="model.select") {
            if(!teams)throw std::runtime_error("Model policy editing is unavailable");
            settings.combat_ai_model=interface_model(runtime.combat_models,request.at("model").get<std::string>()).id;result.combat_ai_changed=result.save=true;
        } else if(type=="council.spawn-team")ui.spawn_faction=integer("value",0,static_cast<int>(world.faction_count())-1);
        else if(type=="council.spawn-class" || type=="council.deploy") {
            if(arena)throw std::runtime_error("Detachment deployment is unavailable in Arena");
            const auto available=choices();const auto id=request.at("class").get<std::string>();const auto found=std::ranges::find_if(available,[&](const auto *unit){return unit->id==id;});
            if(found==available.end())throw std::runtime_error("This class cannot be deployed");
            ui.spawn_unit=static_cast<int>(found-available.begin());
            if(type=="council.deploy") {
                const auto made=world.spawn_detachment(id,ui.spawn_faction,8);
                ui.message=made.empty()?"Deployment rejected by spawn policy or population budget.":"Detachment deployed.";
                return Json{{"accepted",!made.empty()},{"message",made.empty()?"Deployment rejected by spawn policy or population budget.":"Detachment deployed."}};
            }
        } else if(type=="council.restart") {
            if(arena)throw std::runtime_error("Battlefield restart is unavailable here");result.rebuild=true;result.map=settings.map;
        } else if(type=="council.rebind") {
            const auto action=static_cast<Action>(integer("action",0,static_cast<int>(Action::Count)-1));
            if(input.pending_action()==action)input.cancel_binding();else input.rebind(action);
        } else if(type=="council.cancel-bind")input.cancel_binding();
        else if(type=="council.recommended") {
            apply_interface_settings({{"preset",graphics_preset_names[static_cast<unsigned>(runtime.recommended_graphics())]}},settings,runtime);result.save=true;
        } else if(type=="council.world") {
            const auto field=request.at("field").get<std::string>();const auto &value=request.at("value");
            if(field=="weather")settings.weather=static_cast<Weather>(integer("value",0,2));
            else if(field=="combat" && !arena)world.combat=settings.combat=value.get<bool>();
            else if(field=="population" && !arena && world.population_per_team()) {
                const auto population=static_cast<unsigned>(integer("value",0,static_cast<int>(world.max_population_per_team())));world.set_population_per_team(population);settings.population_per_team=population;
            } else if(field=="reinforce" && !arena && value.is_number() && std::isfinite(value.get<double>()) && value>=0 && value<=3)world.reinforce_rate=settings.reinforce_rate=value.get<double>();
            else throw std::runtime_error("This council setting is unavailable");
            result.save=true;
        } else throw std::runtime_error("Unknown council request");
        return Json{{"accepted",true}};
    });
    return result;
}
}
