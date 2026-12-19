#include "ui/interface_score.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "sim/world.hpp"
#include "ui/ui.hpp"
#include "app/runtime.hpp"
#include <imgui.h>
#include <algorithm>
#include <stdexcept>

namespace curved {
namespace {
using Json=nlohmann::json;
Json score_observation(const World &world,bool paused,ImVec2 controls_end,float right_edge,bool interactive) {
    Json teams=Json::array();
    const auto *match=world.arena_match();
    for(int team=0;team<static_cast<int>(world.faction_count());++team) {
        const auto &faction=world.catalog().factions[team];const auto &stats=world.factions()[team];
        teams.push_back({{"id",team},{"name",faction.name},{"short_name",faction.short_name},{"color",faction.color},
            {"kills",stats.kills},{"alive",stats.alive},{"score",match?match->score(team):stats.kills},
            {"wins",match?match->wins(team):0},{"playing",match?match->playing(team):true},{"spawn_paused",world.team_spawn_paused(team)}});
    }
    Json result={{"capabilities",interactive?Json::array({"score.team","score.control"}):Json::array()},
        {"teams",std::move(teams)},{"paused",paused},{"interactive",interactive},
        {"controls_end",{controls_end.x,controls_end.y}},{"right_edge",right_edge},{"arena",nullptr}};
    if(match) {
        const auto &rules=match->rules();Json controls=Json::array();
        for(std::size_t index=0;index<match->controls().size();++index) {
            const auto &control=match->controls()[index];const auto state=arena_post_status(control);
            controls.push_back({{"id",index},{"name",control.name},{"owner",control.owner},{"attacker",control.attacker},
                {"contested",control.contested},{"state",static_cast<int>(state.state)},{"fraction",state.progress},
                {"scoring",state.scoring},{"seconds_left",state.seconds_left},{"progress",control.progress*limits::step},{"duration",control.duration*limits::step}});
        }
        result["arena"]={{"round",match->round()},{"round_limit",rules.round_limit},{"score_limit",rules.score_limit},
            {"kill_points",rules.kill_points},{"death_points",rules.death_points},{"control_points",rules.control_points},
            {"ready",match->ready()},{"placement_failed",match->placement_failed()},{"seconds_left",match->seconds_left(world.stats().ticks)},
            {"last_end",static_cast<int>(match->last_end())},{"last_winner",match->last_winner()},{"controls",std::move(controls)}};
    }
    return result;
}
}
ArenaScoreRequest draw_content_arena_score(ContentInterface &interface,const World &world,bool paused,ImVec2 controls_end,float right_edge,bool interactive) {
    ArenaScoreRequest result;
    interface.widgets("battle-score","score",[&]{return score_observation(world,paused,controls_end,right_edge,interactive);},[&](const Json &request) {
        if(!interactive || !world.arena_match())throw std::runtime_error("Score focus is unavailable");
        const auto type=request.at("type").get<std::string>();
        if(!request.at("id").is_number_integer() || request.at("id")<0 || request.at("id")>10000)throw std::runtime_error("Invalid score focus identity");
        const auto id=request.at("id").get<int>();
        if(type=="score.team" && id>=0 && id<static_cast<int>(world.faction_count()))result.team=id;
        else if(type=="score.control" && id>=0 && id<static_cast<int>(world.arena_match()->controls().size()))result.control=id;
        else throw std::runtime_error("Score focus identity is unavailable");
        return Json{{"accepted",true},{"message",""}};
    });
    const auto output=interface.widget_output("battle-score");
    if(output.contains("bottom") && output.at("bottom").is_number())result.bottom=std::clamp(output.at("bottom").get<float>(),0.f,1e6f);
    return result;
}
void draw_content_battle_score(ContentInterface &interface,const World &world,bool paused,ImVec2 controls_end,float right_edge) {
    if(world.arena_match()){draw_content_arena_score(interface,world,paused,controls_end,right_edge,false);return;}
    interface.widgets("battle-score","score",[&]{return score_observation(world,paused,controls_end,right_edge,false);},[](const Json &){return Json{{"accepted",false}};});
}
UiRequests draw_content_arena_results(UiState &ui,const World &world,AppRuntime &runtime) {
    UiRequests result;const auto *match=world.arena_match();if(!match || !match->complete())return result;
    interface_ui::ImmediateServices services;
    services.feedback=[&](bool activated,std::string_view sound){ui.menu_navigation.sounds.item(activated,sound=="back"?MenuSound::Back:sound=="adjust"?MenuSound::Adjust:MenuSound::Confirm);};
    runtime.content_ui().widgets("arena-results","arena-results",[&] {
        Json rows=Json::array();
        for(unsigned team=0;team<world.faction_count();++team)if(match->playing(team) || match->wins(team))rows.push_back({
            {"name",world.catalog().factions[team].name},{"wins",match->wins(team)},{"score",match->score(team)},{"winner",static_cast<int>(team)==match->match_winner()}});
        return Json{{"capabilities",Json::array({"arena-results.again","arena-results.leave"})},
            {"winner",match->match_winner()<0?std::string{}:world.catalog().factions[match->match_winner()].name},
            {"rows",std::move(rows)},{"rounds",match->round()},{"draws",match->draws()},{"has_lobby",ui.front_menu_available},
            {"notice",ui.message.starts_with("Match restart failed")?ui.message:std::string{}}};
    },[&](const Json &request) {
        if(!world.arena_match() || !world.arena_match()->complete())throw std::runtime_error("Arena results are unavailable");
        if(request.at("type")=="arena-results.again")result.restart=true;
        else if(request.at("type")=="arena-results.leave"){result.return_to_title=ui.front_menu_available;result.quit=!ui.front_menu_available;}
        else throw std::runtime_error("Unknown Arena result request");
        return Json{{"accepted",true}};
    },services);
    return result;
}
}
