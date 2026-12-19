#include "modes/kilnwater/interface_hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include <stdexcept>
namespace curved::kilnwater {
using Json=nlohmann::json;
HudRequests draw_content_hud(HudState &hud,const Match &match,const Battlefield &field,AppRuntime &runtime,
    const std::function<void(const Json &)> &map) {
    HudRequests request;const auto &world=match.world();
    const auto observe=[&] {
        Json teams=Json::array(),towns=Json::array(),landmarks=Json::array(),labels=Json::array();
        const auto top=field.terrain.overview_coordinates(field.source_surface(2977.083,1995.833));
        const auto bottom=field.terrain.overview_coordinates(field.source_surface(1531.25,-172.916));
        const auto chart=[&](h3::Vec point) {const auto uv=field.terrain.overview_coordinates(point);return std::array{(uv[0]-top[0])/(bottom[0]-top[0]),(uv[1]-top[1])/(bottom[1]-top[1])};};
        for(unsigned team=0;team<2;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"label",faction.short_name},{"color",faction.color},{"score",match.score()[team]}});
            towns.push_back({{"pos",chart(field.starts[team].muster)},{"label",team==0?"Southshore":"Tarren Mill"}});
        }
        for(const auto &site:structures())if(site.detailed)landmarks.push_back({{"pos",chart(field.surface(site.site))},{"label",site.name}});
        for(const auto &[site,name]:std::array{std::pair{survey_site(2179.42448,655.52018),"River bridge"},std::pair{survey_site(2200.,1650.),"Hillsbrad Fields"},
            std::pair{survey_site(2482.80827,696.63053),"Barn"},std::pair{survey_site(2880.,1350.),"Darrow Hill"}})labels.push_back({{"pos",chart(field.surface(site))},{"label",name}});
        const auto actor=world.possessed();
        return Json{{"capabilities",Json::array({"kilnwater.resume","kilnwater.restart","kilnwater.title"})},{"phase",static_cast<unsigned>(match.phase())},
            {"scores",hud.scores},{"atlas",hud.atlas},{"paused",hud.paused},{"teams",std::move(teams)},{"title",title},{"target",match.rules().target},
            {"winner",match.winner()},{"decision",static_cast<unsigned>(match.decision())},{"remaining",match.match_time()},{"opens",match.opens_in()},
            {"waiting",match.awaiting_wave()},{"wave",match.wave_in()},{"actor",world.inspect(actor)!=nullptr},{"rank",match.rank(actor)},
            {"honorable",match.honorable_kills(actor)},{"max_rank",max_rank},{"kills_per_rank",kills_per_rank},{"fighter_kills",match.stats().fighter_kills},
            {"guard_kills",match.stats().guard_kills},{"towns",std::move(towns)},{"landmarks",std::move(landmarks)},{"labels",std::move(labels)}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    services.feedback=[&](bool activated,std::string_view){hud.menu.sounds.item(activated);};
    runtime.content_ui().widgets("kilnwater-hud","kilnwater",observe,[&](const Json &command){
        const auto type=command.at("type").get<std::string>();
        if(type=="kilnwater.resume" && match.phase()!=Phase::Complete)request.resume=true;
        else if(type=="kilnwater.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="kilnwater.title" && match.phase()==Phase::Complete)request.title=true;
        else throw std::runtime_error("This battleground control is unavailable");return Json{{"accepted",true}};
    },services);
    const auto output=runtime.content_ui().widget_output("kilnwater-hud");
    if(output.contains("metrics") && output["metrics"].contains("return"))hud.return_button=output["metrics"]["return"].at("id").get<unsigned>();
    return request;
}
}
