#pragma once
#include "modes/tideglass/match.hpp"
#include "ui/game_menu.hpp"

namespace curved {
class AppRuntime;
class Input;
class Renderer;
struct Camera;
struct Settings;
struct UiState;
}

namespace curved::tideglass {

struct HudState {
    GameMenuNavigation menu;
    std::size_t role = 0;
    bool paused = false, map = false;
};

struct HudRequest {
    int join = -1;
    bool watch = false, resume = false, restart = false, title = false, console = false, save = false;
    bool roster_changed = false, combat_changed = false;
    std::optional<SpawnPauses> pauses = std::nullopt;
};

HudRequest draw_hud(HudState &hud, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &overlay, Input &input, Settings &settings,
                    AppRuntime &runtime, const std::string &combat_error);

} // namespace curved::tideglass
