#pragma once

struct ImVec2;

namespace curved {
class World;

void draw_battle_score(const World &world, bool paused, ImVec2 controls_end, float right_edge);
}
