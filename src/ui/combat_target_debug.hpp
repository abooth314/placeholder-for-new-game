#pragma once
#include "ai/combat_perception.hpp"
#include "math/hyperbolic.hpp"
#include <vector>

namespace curved {
struct Actor;
struct Camera;
class World;
struct CombatRequestDebugState;
namespace combat_ai { struct DecisionTrace; }

struct CombatSearchWire {
    // Curves for the near/far arcs and native ground-geodesic joins,
    // lifted onto the corresponding constant-normal-height bound.
    std::vector<std::vector<h3::Vec>> lower, upper;
    std::vector<std::vector<h3::Vec>> uprights;
    std::vector<h3::Vec> bearing;
};
CombatSearchWire combat_search_wire(const h3::Space &space, const combat_ai::SearchGeometry &geometry);
void draw_combat_target_details(const World &world, const Actor &actor, const combat_ai::DecisionTrace *trace,
                                bool &show_empty_slots);
void draw_combat_target_overlay(const World &world, const Actor &actor, const Camera &camera,
                                CombatRequestDebugState &requests);
void draw_combat_perception_outputs(const combat_ai::DecisionTrace &trace);
void draw_combat_perception_inputs(const combat_ai::DecisionTrace &trace);
} // namespace curved
