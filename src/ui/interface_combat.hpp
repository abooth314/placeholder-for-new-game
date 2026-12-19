#pragma once
#include "ui/combat_inspector.hpp"
#include "ai/combat_learner.hpp"
namespace curved {
class AppRuntime;
void draw_content_combat_inspector(CombatInspectorState &,const World &,const Actor &,const combat_ai::Profile *,
    const combat_ai::DecisionTrace *,const combat_ai::Learner *,AppRuntime &,float right_inset);
}
