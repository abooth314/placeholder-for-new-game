#pragma once
#include "modes/stormglass/match.hpp"
#include "ui/game_menu.hpp"

namespace curved {
class AppRuntime;
class Input;
class Renderer;
struct Camera;
struct Settings;
struct UiState;
}

namespace curved::stormglass {

struct HudState {
    GameMenuNavigation navigation;
    bool menu = false, map = false;
    std::size_t role = 0;
    Tick notice_until = 0;
    std::string notice;
    std::string bot_error;
    std::array<unsigned, teams> join_buttons{};
    unsigned return_button = 0;
};

struct HudRequest {
    int join = -1;
    bool resume = false, watch = false, restart = false, exit = false, save = false, map = false;
    bool combat_settings = false, roster_settings = false;
    std::optional<SpawnPauses> spawn_pauses{};
};

HudRequest draw_hud(HudState &hud, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &shell, Settings &settings, Input &input, AppRuntime &runtime);
std::string describe_event(const Match &match, ModeEvent event);

} // namespace curved::stormglass
