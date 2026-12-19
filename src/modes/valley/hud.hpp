#pragma once
#include "modes/valley/match.hpp"
#include "view/renderer.hpp"
#include "ui/game_menu.hpp"

namespace curved {
struct Settings;
struct UiState;
class AppRuntime;
class Input;
}
namespace curved::valley {

struct HudState {
    GameMenuNavigation menu_navigation;
    int role = 0;
    int atlas_region = 0;
    bool deployment = true, paused = false, objectives = false, from_title = false;
    std::string message;
    struct OfficerVisibility {
        Handle actor;
        h3::Vec eye, center;
        std::uint64_t tick = 0, geometry = 0;
        bool clear = false;
    };
    std::array<OfficerVisibility, team_count> general_health{};
};

struct HudRequest {
    int join = -1;
    bool watch = false, restart = false, resume = false, quit = false, console = false, return_to_title = false;
    bool toggle_map = false;
    bool save = false;
    bool combat_ai_changed = false, spawn_roster_changed = false;
    std::optional<h3::Vec> focus;
    std::array<std::optional<int>, team_count> reinforcements{};
};

void style_hud(float scale);
HudRequest draw_hud(HudState &ui, Settings &settings, const Battlefield &field, const Match &match,
                    const Renderer &renderer, const Camera &camera, UiState &shell, Input &input,
                    AppRuntime &runtime, bool show_performance);

} // namespace curved::valley
