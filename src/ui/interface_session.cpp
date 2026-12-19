#include "ui/interface_session.hpp"
#include "ui/interface_settings.hpp"
#include "ui/interface_models.hpp"
#include "ui/interface_teams.hpp"
#include "ui/content_interface.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved {
using Json=nlohmann::json;
SessionContent session_content(const World &world,std::span<const char *const> roles,std::size_t selected,std::size_t teams,
    std::function<void(std::size_t)> select,std::function<void(int)> join) {
    SessionContent result;result.world=&world;result.role=selected;result.team_count=teams;result.role_restricted=true;
    for(const auto *role:roles)result.roles.emplace_back(role);
    result.select_role=std::move(select);result.join=std::move(join);return result;
}
SessionMenuRequests draw_content_session_menu(GameMenuNavigation &,const SessionMenuOptions &options,Settings &settings,Input &input,
    AppRuntime &runtime,const SessionContent &content) {
    SessionMenuRequests result;
    const auto &world=*content.world;
    std::size_t role=std::min(content.role,content.roles.empty()?std::size_t(0):content.roles.size()-1);
    int selected_team=content.team;
    std::vector<std::string> spawn_classes;
    for(const auto &[id,unit]:world.catalog().units)
        if(unit.spawn && (content.role_restricted?std::ranges::find(content.roles,id)!=content.roles.end():unit.menu||unit.reinforce))
            spawn_classes.push_back(id);
    const bool can_pause_spawning=world.arena_match()!=nullptr || world.terrain().recipe().id==arena_session_id;
    const auto observe=[&] {
        auto view=observe_interface_settings(settings,input,runtime);
        view["session"]={{"label",options.session},{"started",options.started},{"message",content.message},{"character_note",content.character_note},
            {"exit_label",options.exit},{"watch_label",options.watch},{"character_label",options.character}};
        view["notice"]=content.message;
        auto &caps=view["capabilities"]=Json::array({"settings.apply","controls.bind","session.watch","session.leave","deployment.role","deployment.join","feedback.open"});
        if(options.started)caps.push_back("session.resume");
        if(options.map)caps.push_back("session.map");
        if(options.restart)caps.push_back("session.restart");
        if(options.console)caps.push_back("console.open");
        if(options.teams)caps.push_back("teams.update");
        if(!runtime.combat_models.entries().empty())caps.push_back("model.select");
        if(content.set_parameter && !content.parameters.empty())caps.push_back("session.parameter");
        view["parameters"]=Json::array();
        for(const auto &parameter:content.parameters)
            view["parameters"].push_back({{"id",parameter.id},{"label",parameter.label},{"value",parameter.value},
                {"min",parameter.minimum},{"max",parameter.maximum},{"boolean",parameter.boolean},{"whole",parameter.whole}});
        view["deployment"]={{"role",content.roles.empty()?"":content.roles[role]},{"roles",Json::array()},{"teams",Json::array()}};
        view["deployment"]["site"]=content.site;
        view["deployment"]["sites"]=Json::array();
        for(const auto &site:content.sites)view["deployment"]["sites"].push_back({{"id",site.id},{"label",site.label},{"allowed",site.allowed}});
        if(content.select_site)caps.push_back("deployment.site");
        if(content.select_team)caps.push_back("deployment.team");
        view["deployment"]["team"]=selected_team>=0 && selected_team<static_cast<int>(world.faction_count())?world.catalog().factions[selected_team].id:"";
        view["deployment"]["pick_team"]=bool(content.select_team);
        for(const auto &id:content.roles) {
            const auto found=world.catalog().units.find(id);if(found==world.catalog().units.end())continue;
            view["deployment"]["roles"].push_back({{"id",id},{"label",found->second.name},{"description",std::to_string(int(found->second.health))+" health"}});
        }
        view["teams"]=observe_interface_teams(settings,world,content.team_count,spawn_classes,can_pause_spawning);
        for(unsigned i=0;i<std::min<unsigned>(static_cast<unsigned>(content.team_count),world.faction_count());++i) {
            const bool allowed=!content.roles.empty() && world.spawn_class_allowed(i,content.roles[role]) && (!content.can_join || content.can_join(i));
            const auto &faction=world.catalog().factions[i];
            view["deployment"]["teams"].push_back({{"id",faction.id},{"label",faction.name},{"allowed",allowed}});
        }
        view.update(observe_interface_models(runtime.combat_models,settings.combat_ai_model));return view;
    };
    const auto admit=[&](const Json &request)->Json {
        const auto type=request.at("type").get<std::string>();bool dismiss=false;
        if(type=="settings.apply") {
            const auto before=settings;apply_interface_settings(request.at("values"),settings,runtime);result.save=true;
            if(content.changed && before.combat_ai_mode!=settings.combat_ai_mode)content.changed(true,false,{});
        } else if(type=="controls.bind") {apply_interface_binding(request,input);result.save=true;}
        else if(type=="session.resume") {result.resume=true;dismiss=true;}
        else if(type=="session.watch") {result.watch=true;dismiss=true;}
        else if(type=="session.leave") {result.exit=true;dismiss=true;}
        else if(type=="session.restart") {result.restart=true;dismiss=true;}
        else if(type=="session.map") {result.map=true;dismiss=true;}
        else if(type=="console.open") {result.console=true;runtime.console.set_open(true);}
        else if(type=="deployment.role") {
            const auto id=request.at("role").get<std::string>();const auto found=std::ranges::find(content.roles,id);
            if(found==content.roles.end())throw std::runtime_error("The selected class is unavailable");
            role=static_cast<std::size_t>(found-content.roles.begin());if(content.select_role)content.select_role(role);
        } else if(type=="deployment.team") {
            const auto id=request.at("team").get<std::string>();int team=-1;
            for(unsigned i=0;i<std::min<unsigned>(static_cast<unsigned>(content.team_count),world.faction_count());++i)
                if(world.catalog().factions[i].id==id)team=static_cast<int>(i);
            if(team<0 || !content.select_team)throw std::runtime_error("This team selection is unavailable");
            selected_team=team;content.select_team(team);
        } else if(type=="deployment.join") {
            std::size_t candidate=role;
            if(request.contains("role")) {
                const auto selected=std::ranges::find(content.roles,request.at("role").get<std::string>());
                if(selected==content.roles.end())throw std::runtime_error("The selected class is unavailable");
                candidate=static_cast<std::size_t>(selected-content.roles.begin());
            }
            const auto id=request.at("team").get<std::string>();int team=-1;
            for(unsigned i=0;i<std::min<unsigned>(static_cast<unsigned>(content.team_count),world.faction_count());++i)if(world.catalog().factions[i].id==id)team=static_cast<int>(i);
            if(team<0 || content.roles.empty() || !world.spawn_class_allowed(team,content.roles[candidate]) || (content.can_join && !content.can_join(team)))
                throw std::runtime_error("Deployment is unavailable for this team and class");
            if(!content.join)throw std::runtime_error("No native deployment owner is available");
            role=candidate;if(content.select_role)content.select_role(role);content.join(team);dismiss=true;
        } else if(type=="deployment.site") {
            const auto id=request.at("site").get<std::string>();
            const auto found=std::ranges::find(content.sites,id,&SessionContent::Site::id);
            if(found==content.sites.end() || !found->allowed || !content.select_site)throw std::runtime_error("The deployment site is unavailable");
            content.select_site(id);
        } else if(type=="model.select") {
            apply_interface_model(request,runtime.combat_models,settings.combat_ai_model);result.save=true;
            if(content.changed)content.changed(true,false,{});
        } else if(type=="session.parameter") {
            const auto id=request.at("parameter").get<std::string>();
            const auto found=std::ranges::find(content.parameters,id,&SessionContent::Parameter::id);
            const auto &value=request.at("value");
            if(found==content.parameters.end() || !value.is_number() || !content.set_parameter)
                throw std::runtime_error("This session parameter is unavailable");
            const double number=value.get<double>();
            if(!std::isfinite(number) || number<found->minimum || number>found->maximum ||
                (found->whole && std::floor(number)!=number) || (found->boolean && number!=0 && number!=1))
                throw std::runtime_error("The session parameter is outside native bounds");
            content.set_parameter(id,number);
        } else if(type=="teams.update") {
            const auto changed=apply_interface_teams(request,settings,world,runtime.combat_models,content.team_count,spawn_classes,can_pause_spawning);
            result.save=true;if(content.changed)content.changed(changed.combat,changed.spawn,changed.pauses);
        } else if(type=="feedback.open") {
            SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;event.key.scancode=SDL_SCANCODE_F10;runtime.feedback.event(runtime.window(),event,runtime.gamepad.id());
        } else throw std::runtime_error("Unknown session command");
        if(dismiss){input.clear();runtime.gamepad.sample(true);}
        return {{"accepted",true},{"message",""},{"dismiss",dismiss}};
    };
    runtime.content_ui().frame(options.window,"session",observe,admit,settings.ui_scale);
    return result;
}
} // namespace curved
