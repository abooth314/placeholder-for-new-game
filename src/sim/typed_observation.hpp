#pragma once
#include "ai/typed_observation.hpp"
namespace curved {
struct Actor;struct UnitDef;struct AttackDef;
combat_ai::TypedObjectFacts observe_typed_actor(const Actor &,const UnitDef &,const AttackDef &,std::uint64_t tick);
}
