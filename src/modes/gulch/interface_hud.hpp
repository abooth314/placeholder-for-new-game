#pragma once
#include "modes/gulch/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::gulch {
HudRequest draw_content_hud(const HudState &,const Match &,const Battlefield &,const Input &,AppRuntime &,bool spectator,
    const std::function<void(const nlohmann::json &)> &map);
}
