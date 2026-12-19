#include "modes/stormglass/interface_hud.hpp"
#include "modes/stormglass/map_projection.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include <algorithm>
#include <stdexcept>
namespace curved::stormglass {
using Json=nlohmann::json;
HudRequest draw_content_hud(HudState &hud,const Match &match,const Battlefield &field,const Input &input,AppRuntime &runtime,
    const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();
    const auto observe=[&] {
        Json teams=Json::array(),courts=Json::array(),supplies=Json::array();const PaperMap paper(field.terrain);const auto &space=field.terrain.space();
        const auto body=world.possessed();const auto *actor=world.inspect(body);Json nearby=nullptr;
        for(unsigned team=0;team<2;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"label",faction.short_name},{"color",faction.color},
                {"score",match.scores()[team]},{"bases",match.owned(team)},{"start",paper.project(space,field.starts[team].origin)}});
        }
        for(unsigned i=0;i<landmarks.size();++i) {
            const auto &court=match.courts()[i];courts.push_back({{"name",match.site_name(i)},{"owner",court.owner},{"contested",court.contested()},
                {"population",court.population},{"control",court.control},{"pos",paper.project(space,field.courts[i])}});
            if(actor && nearby.is_null() && space.dist(actor->position,field.courts[i])<match.rules().capture_radius)nearby=i;
        }
        constexpr std::array names{"Swiftness","Renewal","Fury"};
        for(unsigned i=0;i<caches.size();++i)supplies.push_back({{"pos",paper.project(space,field.supplies[i])},{"name",names[static_cast<unsigned>(caches[i].type)]}});
        const auto channel=match.channel();
        return Json{{"capabilities",Json::array({"stormglass.map","stormglass.restart","stormglass.title"})},{"phase",static_cast<unsigned>(match.phase())},
            {"map",hud.map},{"menu",hud.menu},{"teams",std::move(teams)},{"courts",std::move(courts)},{"supplies",std::move(supplies)},{"aspect",paper.aspect()},
            {"target",match.rules().target},{"winner",match.winner()},{"flag",{{"state",static_cast<unsigned>(match.flag().state)},{"team",match.flag().team},{"pos",paper.project(space,match.flag().point)}}},
            {"nearby",std::move(nearby)},{"channel",channel && channel->actor==body?Json(double(match.now()-channel->began)/std::max<Tick>(1,channel->finishes-channel->began)):Json()},
            {"action",static_cast<unsigned>(match.flag_action(body))},{"waiting",match.phase()==Phase::Battle && match.player_team()>=0 && !body},
            {"countdown",match.countdown()},{"respawn",match.respawn_remaining()},{"activate",SDL_GetScancodeName(input.binding(Action::Activate))},
            {"notice",match.now()<hud.notice_until?hud.notice:std::string{}}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    services.feedback=[&](bool activated,std::string_view){hud.navigation.sounds.item(activated);};
    runtime.content_ui().widgets("stormglass-hud","stormglass",observe,[&](const Json &command){
        const auto type=command.at("type").get<std::string>();
        if(type=="stormglass.map")request.map=true;
        else if(type=="stormglass.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="stormglass.title" && match.phase()==Phase::Complete)request.exit=true;
        else throw std::runtime_error("This battleground control is unavailable");return Json{{"accepted",true}};
    },services);
    const auto output=runtime.content_ui().widget_output("stormglass-hud");
    if(output.contains("metrics") && output["metrics"].contains("return"))hud.return_button=output["metrics"]["return"].at("id").get<unsigned>();
    return request;
}
}
