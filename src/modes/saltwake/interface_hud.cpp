#include "modes/saltwake/interface_hud.hpp"
#include "modes/saltwake/map_view.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include <stdexcept>
namespace curved::saltwake {
using Json=nlohmann::json;
HudRequest draw_content_hud(HudState &hud,const Match &match,const Battlefield &field,const Input &input,AppRuntime &runtime,
    const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();
    const auto observe=[&] {
        Json teams=Json::array(),nodes=Json::array(),gates=Json::array(),channels=Json::array();
        for(unsigned team=0;team<2;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"label",faction.short_name},{"color",faction.color},{"score",match.scores()[team]}});
            for(unsigned gate=0;gate<3;++gate) {
                const auto p=map_coordinates(field.terrain,field.keeps[team].gates[gate].point);
                gates.push_back({{"team",team},{"kind",gate},{"pos",p},{"name",std::string(match.site_name(WestGrave+team))},{"health",match.gates()[team][gate].health}});
            }
        }
        for(unsigned i=0;i<field_nodes;++i)nodes.push_back({{"name",std::string(match.site_name(i))},{"owner",match.nodes()[i].owner},{"claim",match.nodes()[i].claim}});
        const auto body=world.possessed();
        if(body)for(const auto &node:match.nodes())if(node.channel && node.channel->actor==body)channels.push_back(double(match.now()-node.channel->began)/double(node.channel->finishes-node.channel->began));
        return Json{{"capabilities",Json::array({"saltwake.map","saltwake.restart","saltwake.exit"})},{"phase",static_cast<unsigned>(match.phase())},
            {"map",hud.map},{"menu",hud.menu},{"title",title},{"teams",std::move(teams)},{"nodes",std::move(nodes)},{"gates",std::move(gates)},{"channels",std::move(channels)},
            {"target",match.rules().target},{"gate_health",match.rules().gate_health},{"winner",match.winner()},{"countdown",match.countdown()},
            {"respawn",match.respawn_remaining()},{"player_team",match.player_team()},{"actor",bool(body)},{"carrying",body && match.carrying(body)},
            {"prompt",body?match.prompt(body):std::string{}},{"activate",SDL_GetScancodeName(input.binding(Action::Activate))},
            {"notice",match.now()<hud.notice_until?hud.notice:std::string{}},{"stats",{{"captures",match.stats().captures},{"gates",match.stats().gates},{"deaths",match.stats().deaths}}}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    services.feedback=[&](bool activated,std::string_view){hud.navigation.sounds.item(activated);};
    runtime.content_ui().widgets("saltwake-hud","saltwake",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="saltwake.map")request.map=true;
        else if(type=="saltwake.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="saltwake.exit" && match.phase()==Phase::Complete)request.exit=true;
        else throw std::runtime_error("This battleground control is unavailable");
        return Json{{"accepted",true}};
    },services);
    hud.return_button=0;const auto output=runtime.content_ui().widget_output("saltwake-hud");const auto metrics=output.value("metrics",Json::object());
    if(metrics.contains("return"))hud.return_button=metrics.at("return").at("id").get<unsigned>();
    return request;
}
}
