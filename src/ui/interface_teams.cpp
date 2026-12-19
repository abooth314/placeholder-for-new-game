#include "ui/interface_teams.hpp"
#include "ui/interface_models.hpp"
#include "app/settings.hpp"
#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <stdexcept>
namespace curved {
using Json=nlohmann::json;
Json observe_interface_teams(const Settings &settings,const World &world,std::size_t count,std::span<const std::string> available,bool can_pause) {
    Json teams=Json::array();count=std::min(count,world.faction_count());
    for(unsigned i=0;i<count;++i) {
        const auto &faction=world.catalog().factions[i];const auto mode=settings.team_combat_mode(faction,i,static_cast<int>(count));
        const auto configured=settings.teams.find(faction.id);const auto *team=configured==settings.teams.end()?nullptr:&configured->second;
        Json classes=Json::array();for(const auto &id:available)classes.push_back({{"id",id},{"label",world.catalog().units.at(id).name},
            {"enabled",!team || !team->classes || std::ranges::find(*team->classes,id)!=team->classes->end()}});
        teams.push_back({{"id",faction.id},{"label",faction.name},{"color",faction.color},{"count",world.factions()[i].alive},
            {"mode",mode==combat_ai::Mode::Learn?"Learn":mode==combat_ai::Mode::Frozen?"Frozen":"Off"},
            {"model",interface_model_key(settings.team_combat_model(faction))},{"inherit_model",!team || !team->model},
            {"classes",std::move(classes)},{"inherit_classes",!team || !team->classes},{"can_pause",can_pause},{"paused",world.spawn_pauses()[i]},{"learner",nullptr}});
        if(const auto *learner=world.combat_ai_controller(static_cast<int>(i)))teams.back()["learner"]={
            {"device",std::string(learner->device())},{"checkpoint",std::string(learner->checkpoint_status())},{"updates",learner->stats().gpu_updates+learner->stats().cpu_updates}};
    }
    return teams;
}
InterfaceTeamChanges apply_interface_teams(const Json &request,Settings &settings,const World &world,const CombatModelLibrary &library,
    std::size_t count,std::span<const std::string> available,bool can_pause) {
    InterfaceTeamChanges result;const auto id=request.at("team").get<std::string>();int team=-1;
    for(unsigned i=0;i<std::min(count,world.faction_count());++i)if(world.catalog().factions[i].id==id)team=static_cast<int>(i);
    if(team<0)throw std::runtime_error("The selected team is unavailable");
    auto candidate=settings.teams.contains(id)?settings.teams.at(id):TeamSettings{};
    if(request.contains("mode")) {
        const auto mode=request.at("mode").get<std::string>();const auto parsed=combat_ai::mode_from_name(mode=="Learn"?"learn":mode=="Frozen"?"frozen":mode=="Off"?"off":"invalid");
        if(!parsed)throw std::runtime_error("Invalid native team policy mode");candidate.mode=*parsed;result.combat=true;
    }
    if(request.contains("model") || request.value("inherit_model",false)) {
        if(request.value("inherit_model",false) || request.at("model").is_null())candidate.model.reset();
        else candidate.model=interface_model(library,request.at("model").get<std::string>()).id;
        result.combat=true;
    }
    if(request.contains("classes") || request.value("inherit_classes",false)) {
        if(request.value("inherit_classes",false) || request.at("classes").is_null())candidate.classes.reset();
        else {
            const auto classes=request.at("classes").get<std::vector<std::string>>();
            if(classes.size()>available.size())throw std::runtime_error("Invalid spawn roster");std::vector<std::string> validated;
            for(const auto &selected:classes) {
                if(std::ranges::find(available,selected)==available.end() || std::ranges::find(validated,selected)!=validated.end())throw std::runtime_error("An unavailable or repeated class was requested");
                validated.push_back(selected);
            }
            candidate.classes=std::move(validated);
        }
        result.spawn=true;
    }
    if(request.contains("paused")) {
        if(!can_pause || !request.at("paused").is_boolean())throw std::runtime_error("Spawn pausing is unavailable");
        result.pauses=world.spawn_pauses();(*result.pauses)[team]=request.at("paused").get<bool>();
    }
    if(!result.combat && !result.spawn && !result.pauses)throw std::runtime_error("Empty team settings patch");
    settings.teams[id]=std::move(candidate);return result;
}
}
