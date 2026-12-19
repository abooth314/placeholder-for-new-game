#include "ui/interface_spectator.hpp"
#include "ui/interface_actor.hpp"
#include "ui/content_interface.hpp"
#include "ui/ui.hpp"
#include "app/runtime.hpp"
#include <stdexcept>
namespace curved {
SpectatorHud draw_content_spectator_hud(AppRuntime &runtime,UiState &ui,const World &world,Settings &settings,const Input &input,bool offer_selection) {
    using Json=nlohmann::json;ui.sync_spectator(world);
    const auto *actor=world.inspect(ui.spectated);
    const auto *selected=offer_selection && ui.selected!=ui.spectated?spectatable_actor(world,ui.selected):nullptr;
    if(!actor && !selected)return {};
    bool save=false;
    runtime.content_ui().widgets("spectator-hud","spectator",[&] {
        const auto *actor=world.inspect(ui.spectated);
        const auto *selected=offer_selection && ui.selected!=ui.spectated?spectatable_actor(world,ui.selected):nullptr;
        return Json{{"capabilities",Json::array({"spectator.camera","spectator.stop","spectator.start"})},
            {"actor",actor?observe_actor_presentation(world,*actor):Json()},{"selected",selected?Json(world.chat_speaker(*selected)):Json()},
            {"first_person",settings.character_first_person},{"camera_key",SDL_GetScancodeName(input.binding(Action::FirstPerson))}};
    },[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        if(type=="spectator.camera" && spectatable_actor(world,ui.spectated)){settings.character_first_person=!settings.character_first_person;save=true;}
        else if(type=="spectator.stop")ui.spectated={};
        else if(type=="spectator.start" && offer_selection && spectatable_actor(world,ui.selected)){ui.spectated=ui.selected;ui.fallen=false;}
        else throw std::runtime_error("This spectator control is unavailable");
        return Json{{"accepted",true}};
    });
    return {true,save};
}
}
