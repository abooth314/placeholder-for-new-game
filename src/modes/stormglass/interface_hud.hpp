#pragma once
#include "modes/stormglass/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::stormglass {
HudRequest draw_content_hud(HudState &,const Match &,const Battlefield &,const Input &,AppRuntime &,
    const std::function<void(const nlohmann::json &)> &map);
}
