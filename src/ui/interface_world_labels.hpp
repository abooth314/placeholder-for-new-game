#pragma once
#include <nlohmann/json_fwd.hpp>
namespace curved {
class AppRuntime;
nlohmann::json draw_content_world_labels(AppRuntime &,const nlohmann::json &);
}
