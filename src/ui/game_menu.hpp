#pragma once
#include <cstdint>
#include <functional>

namespace curved {
class AppRuntime;
class Audio;
class Input;
struct SessionContent;
struct Settings;

enum class MenuSound { None, Focus, Confirm, Back, Adjust };

class MenuSounds {
  public:
    void item(bool activated = false, MenuSound sound = MenuSound::Confirm);
    void request(MenuSound sound) { pending_ = sound; }
    bool play(Audio &audio);

  private:
    std::uint32_t hovered_ = 0, focused_ = 0, highlighted_ = 0;
    double next_focus_ = 0;
    MenuSound pending_ = MenuSound::None;
};

// Each session owns its navigation state; opening or closing a menu never
// changes the underlying match or its settings.
enum class GameMenuPage { Root, Character, Actions, Teams, Settings, Graphics, Audio, Interface, Controls };

struct GameMenuNavigation {
    GameMenuPage page = GameMenuPage::Root;
    bool focus = true;
    MenuSounds sounds;

    void show(GameMenuPage next) {
        page = next;
        focus = true;
    }
    bool back() {
        if (page == GameMenuPage::Root)
            return false;
        show(page == GameMenuPage::Graphics || page == GameMenuPage::Audio || page == GameMenuPage::Interface ||
                     page == GameMenuPage::Controls
                 ? GameMenuPage::Settings
                 : GameMenuPage::Root);
        sounds.request(MenuSound::Back);
        return true;
    }
};

// A centered, viewport-bounded card with a scrolling body and a pinned Back
// action. The session remains responsible for the contents and requests.
void begin_game_menu(GameMenuNavigation &navigation, const char *window, const char *heading, int action_count = 0,
                     const char *caption = nullptr);
void end_game_menu(GameMenuNavigation &navigation, GameMenuPage displayed_page);
bool game_menu_button(GameMenuNavigation &navigation, const char *label);
void game_menu_centered_text(const char *text);
bool draw_menu_audio_settings(Settings &settings, MenuSounds &sounds);
bool draw_menu_interface_settings(Settings &settings, MenuSounds &sounds);
bool draw_menu_controls_settings(Settings &settings, Input &input, MenuSounds *sounds = nullptr);
bool draw_game_menu_settings(GameMenuNavigation &navigation, GameMenuPage displayed_page,
                             Settings &settings, Input &input, AppRuntime &runtime);

struct SessionMenuOptions {
    const char *window;
    const char *session;
    const char *character = "Character and team";
    const char *watch = "Watch the battle";
    const char *exit = "Return to title";
    bool started = false;
    bool teams = true, map = false, restart = false, console = false;
    const SessionContent *content = nullptr;
};

struct SessionMenuRequests {
    bool resume = false, watch = false, map = false, restart = false, console = false, exit = false, save = false;
};

// One flow for every battle: the mode supplies only its character and team
// controls, while the shared menu owns navigation, actions and settings.
SessionMenuRequests draw_session_menu(GameMenuNavigation &navigation, const SessionMenuOptions &options,
                                      Settings &settings, Input &input, AppRuntime &runtime,
                                      const std::function<void()> &character,
                                      const std::function<void()> &teams);

} // namespace curved
