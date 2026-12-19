#pragma once
#include "modes/saltwake/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::saltwake {
HudRequest draw_content_hud(HudState &,const Match &,const Battlefield &,const Input &,AppRuntime &,
    const std::function<void(const nlohmann::json &)> &map);
}
