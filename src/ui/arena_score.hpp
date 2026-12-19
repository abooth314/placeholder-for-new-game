#pragma once
#include "modes/arena/match.hpp"

struct ImVec2;

namespace curved {
class World;

enum class ArenaPostState { Neutral, Held, Capturing, Assaulted, Contested };
struct ArenaPostStatus {
    ArenaPostState state;
    float progress;
    unsigned seconds_left;
    bool scoring;
};
// Interprets the published objective snapshot; never advances a claim or awards points.
ArenaPostStatus arena_post_status(const ArenaMatch::Control &control);

struct ArenaScoreRequest {
    float bottom = 0;
    int team = -1, control = -1;
};
// Watch can request camera focus. Actor views use the same strip without buttons.
ArenaScoreRequest draw_arena_score(const World &world, bool paused, ImVec2 controls_end, float right_edge,
                                   bool interactive = false);
} // namespace curved
