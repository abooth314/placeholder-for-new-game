#include "modes/tideglass/interface_hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "sim/water.hpp"
#include <stdexcept>
namespace curved::tideglass {
using Json=nlohmann::json;
HudRequest draw_content_hud(HudState &hud,const Match &match,const Input &input,AppRuntime &runtime,const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();
    const auto observe=[&] {
        const auto objectives=match.objective_view();Json teams=Json::array(),sites=Json::array(),notices=Json::array();
        for(unsigned team=0;team<team_count;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"color",faction.color},{"score",match.rules().scores()[team]},{"bases",match.rules().bases(team)}});
        }
        for(unsigned i=0;i<site_count;++i) {
            const auto &post=match.rules().sites()[i];sites.push_back({{"name",std::string(objectives.objectives[i].label)},{"owner",post.owner},{"challenger",post.challenger},
                {"remaining",post.challenger<0?0.:double(post.due-match.now())*limits::step},{"fraction",post.challenger<0?0.:double(post.due-match.now())/double(match.rules().content().claim)}});
        }
        for(auto i=match.notices().rbegin();i!=match.notices().rend() && notices.size()<2;++i) {
            if(match.now()-i->tick>seconds(5) || i->cue==Cue::Muster || ((i->cue==Cue::Pickup || i->cue==Cue::Interrupted) && i->team!=match.player_team()))continue;
            notices.push_back({{"text",i->text},{"team",i->team}});
        }
        const auto *actor=world.inspect(world.possessed());
        return Json{{"capabilities",Json::array({"tideglass.map.close","tideglass.restart","tideglass.title"})},{"phase",static_cast<unsigned>(match.phase())},
            {"map",hud.map},{"paused",hud.paused},{"teams",std::move(teams)},{"sites",std::move(sites)},{"notices",std::move(notices)},{"cap",objectives.cap},
            {"remaining",double(match.phase()==Phase::Preparation?match.rules().content().limit:match.battle_remaining())*limits::step},
            {"winner",match.rules().winner()},{"end",static_cast<unsigned>(match.rules().end())},{"countdown",match.countdown()},{"waiting",match.waiting_at().has_value()},
            {"respawn",match.respawn_remaining()},{"channel",match.channel_site()?Json(*match.channel_site()):Json()},{"fraction",match.channel_fraction()},
            {"nearby",match.nearby_post()?Json(*match.nearby_post()):Json()},{"mounted",actor && actor->mount.phase!=MountPhase::Foot},{"player_team",match.player_team()},
            {"activate",runtime.gamepad.id()?"X / Square":SDL_GetScancodeName(input.binding(Action::Activate))},{"buffs",match.remaining_buffs()},{"buff_names",supply_names},
            {"breath",actor && actor->water.breath.remaining<water::Rules{}.breath_seconds-.1?Json(actor->water.breath.remaining):Json()}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    services.feedback=[&](bool activated,std::string_view){hud.menu.sounds.item(activated);};
    runtime.content_ui().widgets("tideglass-hud","tideglass",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="tideglass.map.close" && hud.map)hud.map=false;
        else if(type=="tideglass.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="tideglass.title" && match.phase()==Phase::Complete)request.title=true;
        else throw std::runtime_error("This battleground control is unavailable");
        return Json{{"accepted",true}};
    },services);return request;
}
}
