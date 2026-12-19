#pragma once
#include "modes/kilnwater/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::kilnwater {
HudRequests draw_content_hud(HudState &, const Match &, const Battlefield &, AppRuntime &,
    const std::function<void(const nlohmann::json &)> &map);
}
