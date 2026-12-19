#include "modes/gulch/interface_hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/team_chat.hpp"
#include <stdexcept>
namespace curved::gulch {
using Json=nlohmann::json;
HudRequest draw_content_hud(const HudState &hud,const Match &match,const Battlefield &field,const Input &input,AppRuntime &runtime,bool spectator,
    const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();
    const auto observe=[&] {
        Json teams=Json::array();for(unsigned team=0;team<team_count;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"label",faction.short_name},{"color",faction.color},
                {"score",match.scores()[team]},{"flag",static_cast<unsigned>(match.flags()[team].state)},{"kills",world.factions()[team].kills}});
        }
        Json hints=Json::array(),halls=Json::array();const auto &space=field.terrain.space();
        const auto point=[&](h3::Vec p){const auto [west,north]=field.terrain.overview_coordinates(p);return Json::array({.5-west*half_length/(2*half_width),.5-north*.5});};
        for(int team=0;team<team_count;++team) {
            for(const auto lane:{Lane::Tunnel,Lane::Ramp,Lane::Graveyard}) {
                const auto path=approach(team,lane);hints.push_back({{"kind","lane"},{"lane",static_cast<unsigned>(lane)},{"pos",point(path[path.size()/2].native(space))}});
            }
            const auto path=roof_approach(team);hints.push_back({{"kind","roof"},{"pos",point(path[path.size()/2].native(space))}});
            hints.push_back({{"kind","grave"},{"team",team},{"pos",point(field.yards[team])}});
            halls.push_back({{"team",team},{"name",bases[team].hall_name},{"pos",point(field.flags[team])}});
        }
        for(unsigned i=0;i<supplies.size();++i)hints.push_back({{"kind","supply"},{"type",static_cast<unsigned>(supplies[i].type)},{"pos",point(field.pickups[i])}});
        const auto *actor=world.inspect(world.possessed());
        Json value={{"capabilities",Json::array({"gulch.resume","gulch.restart","gulch.title"})},{"phase",static_cast<unsigned>(match.phase())},
            {"paused",hud.paused},{"map",hud.map},{"scores",hud.scores},{"spectator",spectator},{"actor",actor!=nullptr},{"player_team",match.player_team()},
            {"teams",std::move(teams)},{"goal",match.captures_to_win()},{"buffs",match.remaining_buffs()},{"respawn",match.respawn_remaining()},
            {"countdown",match.countdown()},{"message",match.message()},{"recent",match.recent_message()},{"flag_action",static_cast<unsigned>(match.flag_action(world.possessed()))},
            {"own_away",actor && match.flags()[actor->faction].state!=FlagState::Home},
            {"bindings",{{"atlas",SDL_GetScancodeName(input.binding(Action::Atlas))},{"activate",SDL_GetScancodeName(input.binding(Action::Activate))}}},
            {"aspect",half_width/half_length},{"map_hints",std::move(hints)},{"map_halls",std::move(halls)},{"reading",nullptr}};
        const auto *reading=world.chat_reading(match.player_team());if(const auto opacity=chat_reading_opacity(reading);opacity>0)value["reading"]={{"sender",reading->sender},{"text",reading->text},{"opacity",opacity}};
        return value;
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    runtime.content_ui().widgets("gulch-hud","gulch",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="gulch.resume" && match.phase()!=Phase::Complete)request.resume=true;
        else if(type=="gulch.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="gulch.title" && match.phase()==Phase::Complete)request.title=true;
        else throw std::runtime_error("This battleground control is unavailable");
        return Json{{"accepted",true}};
    },services);return request;
}
}
