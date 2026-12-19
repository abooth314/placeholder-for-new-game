#pragma once
#include "modes/cinderlock/match.hpp"
#include "ui/game_menu.hpp"

namespace curved {
class AppRuntime;
class Input;
struct Settings;
} // namespace curved

namespace curved::cinderlock {

struct Hud {
    GameMenuNavigation menu;
    std::size_t role = 0;
    bool paused = false, atlas = false, scores = false;
    std::string deployment_error, combat_error;
};

struct Request {
    int join = -1;
    bool watch = false, resume = false, release = false, restart = false, title = false;
    bool settings = false, combat_ai = false, roster = false;
};

Request draw_hud(Hud &hud, Settings &settings, const Match &match, const Battlefield &field, Input &input,
                 AppRuntime &runtime);

} // namespace curved::cinderlock
