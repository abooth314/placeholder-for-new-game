#pragma once
#include "app/input.hpp"
#include "modes/coppermere/match.hpp"
#include "view/renderer.hpp"
#include "ui/game_menu.hpp"

namespace curved { class AppRuntime; struct Settings; struct UiState; }

namespace curved::coppermere {

struct HudState {
    GameMenuNavigation menu_navigation;
    bool paused = false, map = false, scores = false, controller = false;
    int role = 0;
    std::string combat_ai_error;
};

struct HudRequest {
    int join = -1;
    bool watch = false, resume = false, restart = false, return_to_title = false;
    bool combat_ai_changed = false, spawn_roster_changed = false, save = false;
    std::optional<bool> bonus_weekend;
    std::optional<h3::Vec> focus;
};

void style_hud(float scale);
HudRequest draw_hud(HudState &hud, Settings &settings, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &shell, Input &input, AppRuntime &runtime);

} // namespace curved::coppermere
