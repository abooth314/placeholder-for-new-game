#pragma once
#include "sim/entities.hpp"

namespace curved {
class World;
class NativeDebugDraw;
struct CombatRequestDebugState {
    Handle actor;
    std::uint64_t tick = 0, revision = 0, source_revision = 0;
    combat_ai::TerrainReply status = combat_ai::TerrainReply::None;
    std::size_t vertices = 0;
    h3::Vec goal{};
    CombatRouteDrawing route;
    void reset() { *this = {}; }
};
void update_combat_request_debug(CombatRequestDebugState &state, const World &world, const Actor &actor);
void draw_combat_request_details(const CombatRequestDebugState &state, const World &world, const Actor &actor);
void draw_combat_request_overlay(const CombatRequestDebugState &state, const World &world, const Actor &actor,
                                 const NativeDebugDraw &draw);
double combat_effects_debug_radius(const World &world, const Actor &target);
} // namespace curved
