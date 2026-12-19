#pragma once
#include "modes/cinderlock/hud.hpp"
#include <functional>
#include <nlohmann/json_fwd.hpp>
namespace curved::cinderlock {
Request draw_content_hud(const Hud &,const Match &,const Input &,AppRuntime &,const std::function<void(const nlohmann::json &)> &map);
}
