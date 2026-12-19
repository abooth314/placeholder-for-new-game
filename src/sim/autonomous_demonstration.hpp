#pragma once
#include "ai/autonomous_policy.hpp"
#include "content/catalog.hpp"
#include "math/hyperbolic.hpp"

namespace curved {
enum class AutonomousExercise { Combat, Navigation, Riding, Swimming };
// Explicit training-only teacher. Contact selection uses the observation, not
// World actor lookup. Native recipe/space metadata supplies physical units.
combat_ai::AutonomousAction autonomous_demonstration(const combat_ai::AutonomousObservation &,
    const h3::Space &, h3::Vec feet, const AttackDef &, AutonomousExercise,bool experimental_siege=false);
}
