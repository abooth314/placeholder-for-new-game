#pragma once
#include "sim/entities.hpp"
#include "ui/combat_request_debug.hpp"

namespace curved {
class World;
class AppRuntime;
struct Camera;
struct CombatInspectorState {
    Handle selected;
    bool drawing = false;
    bool show_empty_slots = true;
    CombatRequestDebugState requests;
    void select(Handle next) {
        if (selected != next) {
            selected = next;
            drawing = false;
            requests.reset();
        }
    }
};
void draw_combat_inspector(CombatInspectorState &state, const World &world, Handle selected, bool visible,
                           const Camera &camera, float right_inset = 0.f, AppRuntime *runtime = nullptr);
}
