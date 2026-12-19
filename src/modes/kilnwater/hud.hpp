#pragma once

#include "modes/kilnwater/match.hpp"
#include "ui/game_menu.hpp"

namespace curved {
struct UiState;
class Renderer;
struct Camera;
}

namespace curved::kilnwater {

struct HudState {
    GameMenuNavigation menu;
    std::size_t role = 0;
    bool paused = false, atlas = false, scores = false;
    std::array<unsigned, teams> join_buttons{};
    unsigned return_button = 0;
};

struct HudRequests {
    int join = -1;
    std::optional<bool> supplies;
    bool save = false, roster_changed = false, combat_changed = false;
    bool resume = false, watch = false, restart = false, title = false;
};

HudRequests draw_hud(HudState &state, Settings &settings, const Match &match, const Battlefield &field,
                     Renderer &renderer, const Camera &camera, UiState &overlays, Input &input, AppRuntime &runtime,
                     const std::string &combat_error);

} // namespace curved::kilnwater
