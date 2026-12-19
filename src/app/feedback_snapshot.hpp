#pragma once

#include "app/settings.hpp"
#include <nlohmann/json_fwd.hpp>
#include <string_view>

namespace curved {
class World;
struct AudioStats;
struct RenderStats;
struct Camera;
struct Handle;

nlohmann::json feedback_settings(const Settings &settings, const Input &input);
nlohmann::json feedback_battle(const World &world, const Camera &view, const RenderStats &render, const AudioStats &audio,
                               Handle selected);
} // namespace curved
