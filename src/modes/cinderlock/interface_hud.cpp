#include "modes/cinderlock/interface_hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/ui.hpp"
#include "sim/water.hpp"
#include <algorithm>
#include <stdexcept>
namespace curved::cinderlock {
using Json=nlohmann::json;
Request draw_content_hud(const Hud &hud,const Match &match,const Input &input,AppRuntime &runtime,const std::function<void(const Json &)> &map) {
    Request request;const auto &world=match.world();
    const auto observe=[&] {
        Json teams=Json::array(),carts=Json::array();
        for(unsigned team=0;team<2;++team) {
            const auto &faction=world.catalog().factions[team];teams.push_back({{"name",faction.name},{"label",faction.short_name},{"color",faction.color},{"score",match.score().totals[team]},{"kills",world.factions()[team].kills}});
        }
        for(unsigned i=0;i<cart_count;++i) {
            const auto &cart=match.carts()[i];carts.push_back({{"name",match.line_name(i)},{"active",cart.active},{"owner",cart.control.owner()},{"occupants",cart.control.occupants}});
        }
        const auto body=world.possessed();const auto *actor=world.inspect(body);Json local=nullptr,points=nullptr,breath=nullptr;
        if(actor) {
            const auto &space=world.terrain().space();double distance=match.rules().control_radius+1;
            for(unsigned i=0;i<cart_count;++i) {
                const auto &cart=match.carts()[i];if(!match.in_control(*actor,cart))continue;
                const auto proximity=space.dist(actor->position,cart.pose.point);if(proximity>=distance)continue;distance=proximity;
                local={{"name",match.line_name(i)},{"occupants",cart.control.occupants},{"pressure",double(cart.control.pressure)/match.rules().meter}};
            }
            constexpr water::Rules swimming;if(actor->water.breath.remaining<swimming.breath_seconds-.05)breath={{"remaining",actor->water.breath.remaining},{"maximum",swimming.breath_seconds}};
        }
        if(const auto fork=match.local_points(body)) {
            const auto &state=match.points()[*fork];points={{"name",match.switch_name(*fork)},{"operating",bool(state.operator_body)},
                {"progress",std::clamp(1.-double(state.ends-match.now())/match.rules().points_cast,0.,1.)},
                {"cooldown",match.now()<state.cooldown?double(state.cooldown-match.now())*limits::step:0.},
                {"mounted",actor && actor->mount.traveling()},{"destination",match.depot_name(branch_depots[*fork][1-state.branch])}};
        }
        return Json{{"capabilities",Json::array({"cinderlock.resume","cinderlock.release","cinderlock.restart","cinderlock.title"})},
            {"phase",static_cast<unsigned>(match.phase())},{"atlas",hud.atlas},{"paused",hud.paused},{"scores",hud.scores},{"teams",std::move(teams)},{"carts",std::move(carts)},
            {"cap",match.rules().cap},{"winner",match.score().winner},{"countdown",match.gate_countdown()},{"message",match.message()},{"recent",match.recent_message()},
            {"actor",actor!=nullptr},{"local_control",std::move(local)},{"points",std::move(points)},{"breath",std::move(breath)},{"fallen",match.fallen()},
            {"released",match.released()},{"wave",match.wave_countdown()},{"bindings",{{"atlas",SDL_GetScancodeName(input.binding(Action::Atlas))},{"activate",SDL_GetScancodeName(input.binding(Action::Activate))}}}};
    };
    interface_ui::ImmediateServices services;services.canvases["map"]=map;
    runtime.content_ui().widgets("cinderlock-hud","cinderlock",observe,[&](const Json &command) {
        const auto type=command.at("type").get<std::string>();
        if(type=="cinderlock.resume" && match.phase()!=Phase::Complete)request.resume=true;
        else if(type=="cinderlock.release" && match.fallen() && !match.released() && match.phase()!=Phase::Complete)request.release=true;
        else if(type=="cinderlock.restart" && match.phase()==Phase::Complete)request.restart=true;
        else if(type=="cinderlock.title" && match.phase()==Phase::Complete)request.title=true;
        else throw std::runtime_error("This battleground control is unavailable");
        return Json{{"accepted",true}};
    },services);return request;
}
}
