#include "app/input.hpp"
#include <algorithm>
namespace curved {
namespace {
constexpr struct {
    Action action;
    SDL_Scancode key;
} flight_aliases[] = {
    {Action::Forward, SDL_SCANCODE_UP}, {Action::Back, SDL_SCANCODE_DOWN},
    {Action::Left, SDL_SCANCODE_LEFT}, {Action::Right, SDL_SCANCODE_RIGHT},
    {Action::Sprint, SDL_SCANCODE_LSHIFT}, {Action::Sprint, SDL_SCANCODE_RSHIFT},
    {Action::Secondary, SDL_SCANCODE_LCTRL}, {Action::Secondary, SDL_SCANCODE_RCTRL},
};
}
Input::Input()
    : keys_{SDL_SCANCODE_W,   SDL_SCANCODE_S,     SDL_SCANCODE_A,  SDL_SCANCODE_D,    SDL_SCANCODE_R,
            SDL_SCANCODE_C,   SDL_SCANCODE_Q,     SDL_SCANCODE_E,  SDL_SCANCODE_F6,   SDL_SCANCODE_V,
            SDL_SCANCODE_P,   SDL_SCANCODE_X,     SDL_SCANCODE_F,  SDL_SCANCODE_O,    SDL_SCANCODE_M,
            SDL_SCANCODE_K,   SDL_SCANCODE_F2,    SDL_SCANCODE_G,  SDL_SCANCODE_H,    SDL_SCANCODE_T,
            SDL_SCANCODE_F4,  SDL_SCANCODE_GRAVE, SDL_SCANCODE_F1, SDL_SCANCODE_SPACE, SDL_SCANCODE_LSHIFT,
            SDL_SCANCODE_LCTRL, SDL_SCANCODE_TAB, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_RETURN, SDL_SCANCODE_F8,
            SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_LALT, SDL_SCANCODE_Z} {}
const char *action_name(Action a) {
    static const char *names[] = {"Move forward",
                                  "Move back",
                                  "Move left",
                                  "Move right",
                                  "Fly up",
                                  "Dive / fly down",
                                  "Orbit left",
                                  "Orbit right",
                                  "Pause / resume",
                                  "Toggle free flight",
                                  "Possess / release unit",
                                  "Use unit ability",
                                  "Focus battle",
                                  "Overview",
                                  "Battlefields",
                                  "Diplomacy",
                                  "War council",
                                  "Native inspector",
                                  "Field guide",
                                  "Select next unit",
                                  "Main menu",
                                  "Developer console",
                                  "First / third person",
                                  "Jump",
                                  "Sprint (hold)",
                                  "Secondary ability",
                                  "Tactical map",
                                  "Activate / interact",
                                  "Team chat",
                                  "Fast-forward without graphics or audio",
                                  "Class ability 1", "Class ability 2", "Class ability 3", "Inspect HUD (hold)",
                                  "Mount / dismount"};
    return names[static_cast<unsigned>(a)];
}
void Input::begin_frame() {
    pressed_.fill(false);
}
void Input::clear() {
    down_.fill(false);
    pressed_.fill(false);
    key_held_.fill(false);
}
void Input::rebind(Action a) {
    pending_ = a;
    clear();
}
bool Input::set_binding(Action a, int code) {
    if (code < SDL_SCANCODE_UNKNOWN || code >= SDL_SCANCODE_COUNT || code == SDL_SCANCODE_ESCAPE ||
        code == SDL_SCANCODE_F10)
        return false;
    const auto index = static_cast<unsigned>(a);
    const auto prior = keys_[index];
    for (unsigned i = 0; i < keys_.size(); ++i)
        if (code != SDL_SCANCODE_UNKNOWN && i != index && keys_[i] == code)
            keys_[i] = prior;
    keys_[index] = static_cast<SDL_Scancode>(code);
    return true;
}
bool Input::uses_key(SDL_Scancode key) const {
    return key != SDL_SCANCODE_UNKNOWN && std::ranges::find(keys_, key) != keys_.end();
}
bool Input::fast_forward_requested(const SDL_Event &event) const {
    const auto key = binding(Action::FastForward);
    return !pending_ && key != SDL_SCANCODE_UNKNOWN && event.type == SDL_EVENT_KEY_DOWN &&
           !event.key.repeat && event.key.scancode == key;
}
SDL_Scancode Input::console_key() const {
    const auto shortcut = binding(Action::Console);
    return shortcut == SDL_SCANCODE_UNKNOWN ? SDL_SCANCODE_GRAVE : shortcut;
}
bool Input::event(const SDL_Event &e, bool capture) {
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        clear();
        return false;
    }
    if (e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP)
        return false;
    if (pending_) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            if (e.key.scancode != SDL_SCANCODE_ESCAPE && e.key.scancode != SDL_SCANCODE_UNKNOWN)
                set_binding(*pending_, e.key.scancode);
            pending_.reset();
            clear();
            return true;
        }
        return false;
    }
    if (capture) {
        clear();
        return false;
    }
    if (e.key.scancode > SDL_SCANCODE_UNKNOWN && e.key.scancode < SDL_SCANCODE_COUNT)
        key_held_[e.key.scancode] = e.type == SDL_EVENT_KEY_DOWN;
    for (unsigned i = 0; i < keys_.size(); ++i)
        if (keys_[i] != SDL_SCANCODE_UNKNOWN && keys_[i] == e.key.scancode) {
            down_[i] = e.type == SDL_EVENT_KEY_DOWN;
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat)
                pressed_[i] = true;
        }
    return false;
}
RebindResult Input::rebind_event(const SDL_Event &e, Input &profile) {
    if (!pending_)
        return RebindResult::Waiting;
    const auto action = *pending_;
    if (!event(e, true))
        return RebindResult::Waiting;
    if (e.key.scancode == SDL_SCANCODE_UNKNOWN)
        return RebindResult::Cancelled;
    const auto before = profile.keys_;
    if (!profile.set_binding(action, e.key.scancode))
        return RebindResult::Cancelled;
    return before == profile.keys_ ? RebindResult::Unchanged : RebindResult::Changed;
}
bool Input::down(Action a) const {
    return down_[static_cast<unsigned>(a)];
}
bool Input::flight_down(Action a) const {
    return down(a) || std::ranges::any_of(flight_aliases, [&](const auto &alias) {
        return alias.action == a && key_held_[alias.key] && !uses_key(alias.key);
    });
}
bool Input::pressed(Action a) const {
    return pressed_[static_cast<unsigned>(a)];
}
} // namespace curved
