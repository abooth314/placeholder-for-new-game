#include "ui/match_hud.hpp"
#include "app/input.hpp"
#include "modes/pack_match.hpp"
#include "sim/world.hpp"
#include <SDL3/SDL.h>
#include "ui/content_interface.hpp"

namespace curved {
void draw_pack_match_hud(ContentInterface &interface,PackMatchSession &match,const World &world,const Input &input) {
    using Json=nlohmann::json;
    const auto observe=[&] {
        const auto &view=match.view();Json scores=Json::array(),objectives=Json::array();
        for(std::size_t team=0;team<view.scores.size();++team)scores.push_back({{"label",world.catalog().factions[team].short_name},{"value",view.scores[team]}});
        for(const auto &objective:view.objectives)objectives.push_back({{"label",std::string(objective.label)},
            {"owner",objective.owner>=0?world.catalog().factions[objective.owner].short_name:std::string{}},
            {"attacked",objective.attacker>=0},{"progress",objective.progress}});
        const bool available=world.possessed() && !view.complete && !view.preparing;
        return Json{{"capabilities",available?Json::array({"objectives.interact"}):Json::array()},
            {"title",std::string(view.title)},{"score_label",std::string(view.score_label)},{"scores",std::move(scores)},
            {"cap",view.cap},{"preparing",view.preparing},{"complete",view.complete},{"remaining",view.remaining*limits::step},
            {"winner",view.winner>=0?world.catalog().factions[view.winner].name:std::string{}},{"objectives",std::move(objectives)},
            {"can_interact",available},{"binding",SDL_GetScancodeName(input.binding(Action::Activate))},{"error",match.script_error()}};
    };
    interface.widgets("pack-objectives","objectives",observe,[&](const Json &request) {
        const auto &view=match.view();
        if(request.at("type")!="objectives.interact" || !world.possessed() || view.complete || view.preparing)return Json{{"accepted",false}};
        match.interact(world.possessed());return Json{{"accepted",true}};
    });
}
} // namespace curved
