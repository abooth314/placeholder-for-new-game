#pragma once
#include "core/ability_slot.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <optional>
namespace curved {
enum class Action {
    Forward,
    Back,
    Left,
    Right,
    Rise,
    Descend,
    OrbitLeft,
    OrbitRight,
    Pause,
    Freecam,
    Possess,
    Ability,
    Focus,
    Overview,
    Maps,
    Diplomacy,
    Council,
    Inspect,
    Help,
    SelectNext,
    Menu,
    Console,
    FirstPerson,
    Jump,
    Sprint,
    Secondary,
    Atlas,
    Activate,
    Chat,
    FastForward,
    ClassAbility1,
    ClassAbility2,
    ClassAbility3,
    HudCursor,
    Mount,
    Count
};
inline constexpr std::array<Action, extra_ability_slots> class_ability_actions{
    Action::ClassAbility1, Action::ClassAbility2, Action::ClassAbility3};
const char *action_name(Action action);
enum class RebindResult { Waiting, Cancelled, Unchanged, Changed };
class Input {
  public:
    Input();
    bool event(const SDL_Event &event, bool capture);
    bool down(Action action) const;
    bool flight_down(Action action) const;
    bool pressed(Action action) const;
    void begin_frame();
    void clear();
    void rebind(Action action);
    bool binding() const {
        return pending_.has_value();
    }
    std::optional<Action> pending_action() const { return pending_; }
    void cancel_binding() { pending_.reset(); clear(); }
    // Commit only the selected key to the saved profile; the live input may
    // contain temporary mode-specific bindings that must not be persisted.
    RebindResult rebind_event(const SDL_Event &event, Input &profile);
    SDL_Scancode binding(Action action) const {
        return keys_[static_cast<unsigned>(action)];
    }
    bool set_binding(Action action, int code);
    bool uses_key(SDL_Scancode key) const;
    bool fast_forward_requested(const SDL_Event &event) const;
    SDL_Scancode console_key() const;

  private:
    std::array<SDL_Scancode, static_cast<unsigned>(Action::Count)> keys_;
    std::array<bool, static_cast<unsigned>(Action::Count)> down_{}, pressed_{};
    std::array<bool, SDL_SCANCODE_COUNT> key_held_{};
    std::optional<Action> pending_;
};
} // namespace curved
