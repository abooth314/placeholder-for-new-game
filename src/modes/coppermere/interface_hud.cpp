#include "modes/coppermere/interface_hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/team_chat.hpp"
#include <imgui.h>
#include <algorithm>
#include <stdexcept>
namespace curved::coppermere {
using Json=nlohmann::json;
HudRequest draw_content_hud(const HudState &hud,const Match &match,const Battlefield &field,const Camera &camera,const Input &input,AppRuntime &runtime,
    const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();const auto &space=field.terrain.space();const auto display=ImGui::GetIO().DisplaySize;
    const auto observe=[&] {
        const auto objectives=match.objective_view();Json teams=Json::array(),sites=Json::array(),notices=Json::array(),labels=Json::array();
        for(unsigned team=0;team<team_count;++team) {
            const auto &faction=world.catalog().factions[team];const auto &score=match.rules().scores()[team];
            teams.push_back({{"name",faction.name},{"color",faction.color},{"resources",score.resources},{"bases",score.bases},{"most_bases",score.most_bases},{"kills",world.factions()[team].kills},
                {"honor",score.honor},{"reputation",score.reputation},{"marks",score.marks}});
        }
        const auto corner_a=field.terrain.overview_coordinates(Location{-365,259,0}.native(space));
        const auto corner_b=field.terrain.overview_coordinates(Location{367,-244,0}.native(space));
        for(unsigned i=0;i<site_count;++i) {
            const auto &site=field.objectives[i];const auto &control=match.rules().sites()[i];const auto p=field.terrain.overview_coordinates(site.flag);
            sites.push_back({{"id",i},{"name",std::string(objectives.objectives[i].label)},{"owner",control.owner},{"attacker",control.attacker},
                {"seconds",control.attacker<0?0:unsigned((control.capture_at-match.now()+29)/30)},{"map",{(p[0]-corner_a[0])/(corner_b[0]-corner_a[0]),(p[1]-corner_a[1])/(corner_b[1]-corner_a[1])}}});
            if(match.supplies()[i].available && (match.player_team()<0 || control.secured()==match.player_team())) {
                const auto pickup=field.terrain.overview_coordinates(site.pickup);
                sites.back()["pickup"]={{"name",pickup_names[static_cast<unsigned>(match.supplies()[i].type)]},{"pos",{(pickup[0]-corner_a[0])/(corner_b[0]-corner_a[0]),(pickup[1]-corner_a[1])/(corner_b[1]-corner_a[1])}}};
            }
            if(hud.paused || hud.map || hud.scores || match.phase()==Phase::Deployment || match.phase()==Phase::Complete)continue;
            const auto at=space.offset(site.flag,0,5.4,0);if(space.dist(at,camera.position)>155)continue;
            const auto projected=CameraRig::project(at,camera,int(display.x),int(display.y));
            if(projected.visible && world.visible_at(camera.position,at))labels.push_back({{"site",i},{"pos",{projected.x,projected.y}}});
        }
        for(const auto &notice:match.notices())if(match.now()-notice.time<=seconds(9))notices.push_back({{"message",notice.message},{"team",notice.team}});
        Json value={{"capabilities",Json::array({"coppermere.resume","coppermere.restart","coppermere.title","coppermere.focus"})},
            {"phase",static_cast<unsigned>(match.phase())},{"scores",hud.scores},{"map",hud.map},{"paused",hud.paused},{"controller",hud.controller},
            {"player_team",match.player_team()},{"teams",std::move(teams)},{"sites",std::move(sites)},{"notices",std::move(notices)},{"labels",std::move(labels)},
            {"cap",objectives.cap},{"winner",match.rules().winner()},{"countdown",match.countdown()},{"channel_fraction",match.channel_fraction()},
            {"channel",match.channel_site()?Json(*match.channel_site()):Json()},{"nearby",match.nearby_flag()?Json(*match.nearby_flag()):Json()},
            {"flag_hint",std::string(match.flag_interaction_hint())},
            {"respawn",match.respawn_remaining()},{"waiting",match.waiting_at().has_value()},{"buffs",match.remaining_buffs()},{"actor",bool(world.possessed())},
            {"bindings",{{"atlas",SDL_GetScancodeName(input.binding(Action::Atlas))},{"activate",SDL_GetScancodeName(input.binding(Action::Activate))}}},{"tally",nullptr},{"reading",nullptr}};
        if(const auto *tally=match.player_tally())value["tally"]={{"assaults",tally->assaults},{"defenses",tally->defenses},{"deaths",tally->deaths},{"pickups",tally->pickups}};
        const auto *reading=world.chat_reading(match.player_team());if(const auto opacity=chat_reading_opacity(reading);opacity>0)value["reading"]={{"sender",reading->sender},{"text",reading->text},{"opacity",opacity}};
        auto area=title;if(const auto *viewer=world.inspect(camera.spectator?camera.spectator:world.possessed())) {
            const auto [west,north,height]=space.fermi(viewer->position);(void)height;area=field_area(-west,north);
        }
        value["area"]=std::string(area);return value;
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    runtime.content_ui().widgets("coppermere-hud","coppermere",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="coppermere.resume" && match.phase()!=Phase::Complete)request.resume=true;
        else if(type=="coppermere.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="coppermere.title" && match.phase()==Phase::Complete)request.return_to_title=true;
        else if(type=="coppermere.focus" && hud.map && match.player_team()<0) {
            const auto &site=command.at("site");if(!site.is_number_integer() || site<0 || site>=site_count)throw std::runtime_error("Unavailable objective");request.focus=field.objectives[site.get<unsigned>()].flag;
        } else throw std::runtime_error("This battleground control is unavailable");
        return Json{{"accepted",true}};
    },services);
    return request;
}
}
