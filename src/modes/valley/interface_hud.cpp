#include "modes/valley/interface_hud.hpp"
#include "modes/valley/landform.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <imgui.h>
namespace curved::valley {
using Json=nlohmann::json;
namespace {
int passage_region(Landmark value) {
    switch(value){case Landmark::Postern:return 3;case Landmark::WinterCamp:return 5;case Landmark::StonewakeRuins:return 4;case Landmark::Watergate:return 2;default:return 1;}
}
}
HudRequest draw_content_hud(HudState &hud,const Match &match,const Battlefield &field,const Camera &camera,const UiState &shell,const Input &input,
    AppRuntime &runtime,bool spectator_visible,const std::function<void(const Json &)> &map) {
    HudRequest request;const auto &world=match.world();const auto &space=field.terrain.space();
    const auto observe=[&] {
        Json teams=Json::array(),sites=Json::array(),paths=Json::array(),notices=Json::array(),general=nullptr,markers=Json::array();
        double closest=32;const auto display=ImGui::GetIO().DisplaySize;
        for(int team=0;team<team_count;++team) {
            const auto &state=match.teams()[team];const auto &faction=world.catalog().factions[team];const auto *officer=world.inspect(state.general);
            teams.push_back({{"name",faction.name},{"label",faction.short_name},{"stock",state.reinforcements},{"cap",state.reinforcement_cap},{"towers",state.standing_towers},
                {"field",match.field_alive(team)},{"guards",world.factions()[guard_faction(team)].alive},{"general",officer?Json(space.fermi(officer->position)):Json()},
                {"general_name",match.general_definition(team).name}});
            if(team==match.player_team() || !officer)continue;
            const auto center=space.offset(officer->position,0,1.45,0);const auto distance=space.dist(camera.position,center);
            if(distance>=closest || !CameraRig::project(center,camera,int(display.x),int(display.y)).visible)continue;
            auto &sample=hud.general_health[team];const auto tick=world.stats().ticks,geometry=world.geometry_revision();
            if(sample.actor!=officer->handle || sample.geometry!=geometry || tick>sample.tick+3 || space.dist(camera.position,sample.eye)>.5 || space.dist(center,sample.center)>.35)
                sample={officer->handle,camera.position,center,tick,geometry,world.visible_at(camera.position,center)};
            if(sample.clear){closest=distance;general={{"team",team},{"name",match.general_definition(team).name},{"health",officer->values.health()},{"maximum",officer->values.effective(Value::MaxHealth)},{"towers",state.standing_towers}};}
        }
        for(unsigned i=0;i<field.sites.size();++i) {
            const auto &site=field.sites[i];const auto &state=match.sites()[i];sites.push_back({{"id",i},{"name",match.site_name(i)},{"kind",static_cast<unsigned>(site.kind)},
                {"pos",space.fermi(site.flag)},{"owner",state.owner},{"assault",state.assault},{"channel",state.channel},{"fraction",double(state.channelled)/channel_ticks},
                {"remaining",double(state.resolves-std::min(state.resolves,world.stats().ticks))*limits::step},{"destroyed",state.destroyed},{"contested",state.contested}});
            if(state.destroyed)continue;const auto elevated=space.offset(site.flag,0,5.15,0);const auto p=CameraRig::project(elevated,camera,int(display.x),int(display.y));
            if(p.visible && space.dist(camera.position,elevated)<=60)markers.push_back({{"site",i},{"pos",{p.x,p.y}}});
        }
        unsigned path_id=0;for(const auto &path:passages())paths.push_back({{"id",path_id++},{"name",path.name},{"pos",space.fermi(field.landmark_point(path))},{"region",passage_region(path.landmark)}});
        unsigned shown=0;for(auto i=match.notices().rbegin();i!=match.notices().rend() && shown<3;++i,++shown)if(world.stats().ticks-i->tick<=270)notices.push_back({{"text",i->text},{"team",i->team}});
        const auto selected=world.object(shell.selected);const auto *reading=world.chat_reading(match.player_team());const auto opacity=chat_reading_opacity(reading);
        return Json{{"capabilities",Json::array({"valley.map","valley.region","valley.passage","valley.focus","valley.restart","valley.exit"})},{"deployment",hud.deployment},{"paused",hud.paused},
            {"objectives",hud.objectives},{"console",runtime.console.open},{"from_title",hud.from_title},{"region",hud.atlas_region},{"teams",std::move(teams)},{"sites",std::move(sites)},
            {"paths",std::move(paths)},{"notices",std::move(notices)},{"general",std::move(general)},{"markers",std::move(markers)},{"elapsed",world.time()},
            {"result",{{"reason",static_cast<unsigned>(match.result().reason)},{"winner",match.result().winner}}},{"player_team",match.player_team()},{"actor",world.inspect(world.possessed())!=nullptr},
            {"spectator",spectator_visible},{"selected",selected?Json{{"name",selected->name},{"team",selected->faction}}:Json()},
            {"countdown",match.countdown()},{"preparation",battleground_preparation_seconds},{"respawn",match.respawn_remaining()},
            {"nearby",match.nearby_flag()?Json(*match.nearby_flag()):Json()},
            {"reading",opacity>0?Json{{"sender",reading->sender},{"text",reading->text},{"opacity",opacity}}:Json()},
            {"bindings",{{"atlas",!shell.controller.empty()?"Back":SDL_GetScancodeName(input.binding(Action::Atlas))},{"console",SDL_GetScancodeName(input.console_key())},
                {"activate",!shell.controller.empty() || input.binding(Action::Activate)==SDL_SCANCODE_UNKNOWN?"X / Square":SDL_GetScancodeName(input.binding(Action::Activate))}}},
            {"regions",Json::array({{{"length",north_limit+30},{"width",410},{"center",0}},{{"length",188},{"width",167},{"center",0}},{{"length",156},{"width",128},{"center",north_limit-156}},
                {{"length",156},{"width",128},{"center",156-north_limit}},{{"length",169},{"width",153},{"center",478}},{{"length",171},{"width",169},{"center",-480}}})}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;services.feedback=[&](bool active,std::string_view){hud.menu_navigation.sounds.item(active);};
    runtime.content_ui().widgets("valley-hud","valley",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="valley.map")request.toggle_map=true;
        else if(type=="valley.region") {const auto value=command.at("region");if(!value.is_number_integer() || value<0 || value>5)throw std::runtime_error("Map region is unavailable");hud.atlas_region=value.get<int>();}
        else if(type=="valley.passage") {
            const auto value=command.at("index");if(!value.is_number_integer() || value<0 || value>=passages().size())throw std::runtime_error("Passage is unavailable");
            const auto &path=passages()[value.get<unsigned>()];hud.atlas_region=passage_region(path.landmark);if(match.player_team()<0)request.focus=field.landmark_point(path);
        }
        else if(type=="valley.restart" && match.result().reason!=EndReason::Running)request.restart=true;
        else if(type=="valley.exit" && match.result().reason!=EndReason::Running){request.return_to_title=hud.from_title;request.quit=!hud.from_title;}
        else if(type=="valley.focus" && match.player_team()<0) {
            const auto kind=command.at("kind").get<std::string>();const auto index=command.value("index",-1);
            if(kind=="site" && index>=0 && unsigned(index)<field.sites.size())request.focus=field.sites[index].flag;
            else if(kind=="general" && index>=0 && index<team_count){if(const auto *actor=world.inspect(match.teams()[index].general))request.focus=actor->position;}
            else if(kind=="passage" && index>=0 && unsigned(index)<passages().size())request.focus=field.landmark_point(passages()[index]);
            else if(kind=="point") {
                const auto point=command.at("point").get<std::array<double,2>>();const auto region=command.at("region").get<unsigned>();const double ratio=command.at("ratio").get<double>();
                if(region>5 || point[0]<0 || point[0]>1 || point[1]<0 || point[1]>1 || !std::isfinite(ratio) || ratio<=0 || ratio>16)throw std::runtime_error("Map point is outside bounds");
                constexpr std::array length{north_limit+30.,188.,156.,156.,169.,171.},width{410.,167.,128.,128.,153.,169.},center{0.,0.,north_limit-156.,156.-north_limit,478.,-480.};
                const auto half=std::clamp(length[region]*ratio,width[region],1100.);request.focus=field.terrain.overview_point(std::lerp(-half,half,point[0])/north_limit,(center[region]+std::lerp(length[region],-length[region],point[1]))/north_limit);
            } else throw std::runtime_error("Map focus is unavailable");
        } else throw std::runtime_error("This battleground control is unavailable");return Json{{"accepted",true}};
    },services);return request;
}
}
