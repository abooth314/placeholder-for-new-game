#pragma once
#include "modes/valley/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::valley {
HudRequest draw_content_hud(HudState &,const Match &,const Battlefield &,const Camera &,const UiState &,const Input &,
    AppRuntime &,bool spectator_visible,const std::function<void(const nlohmann::json &)> &map);
}
