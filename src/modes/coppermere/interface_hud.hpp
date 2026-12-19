#pragma once
#include "modes/coppermere/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::coppermere {
HudRequest draw_content_hud(const HudState &,const Match &,const Battlefield &,const Camera &,const Input &,AppRuntime &,
    const std::function<void(const nlohmann::json &)> &map);
}
