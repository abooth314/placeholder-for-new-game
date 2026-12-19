#pragma once
#include "modes/gulch/match.hpp"
#include "ui/game_menu.hpp"
#include <string>

namespace curved {
class AppRuntime;
class Input;
class Renderer;
struct Settings;
struct UiState;
struct Camera;
} // namespace curved

namespace curved::gulch {

struct HudState {
    GameMenuNavigation menu_navigation;
    std::size_t role = 0;
    bool paused = false, map = false, scores = false;
    std::string combat_ai_error;
};
struct HudRequest {
    int join = -1;
    bool watch = false, resume = false, restart = false, title = false, save = false, combat_ai_changed = false;
    bool spawn_roster_changed = false;
};
HudRequest draw_hud(HudState &state, Settings &settings, const Match &match, const Battlefield &field,
                    const Renderer &renderer, const Camera &camera, UiState &shell, Input &input, AppRuntime &runtime);

} // namespace curved::gulch
