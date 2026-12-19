#pragma once
#include "modes/tideglass/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::tideglass {
HudRequest draw_content_hud(HudState &,const Match &,const Input &,AppRuntime &,
    const std::function<void(const nlohmann::json &)> &map);
}
