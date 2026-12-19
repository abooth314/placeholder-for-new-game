#pragma once
#include <nlohmann/json_fwd.hpp>
namespace curved {
class World;struct Actor;
nlohmann::json observe_actor_presentation(const World &,const Actor &);
nlohmann::json observe_actor_pool_rows(const Actor &);
nlohmann::json observe_actor_cast(const World &,const Actor &);
}
