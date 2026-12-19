#include "app/gamepad.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace curved {
Gamepad::~Gamepad() {
    close();
}
void Gamepad::close() {
    if (device_) {
        SDL_CloseGamepad(device_);
        device_ = nullptr;
    }
    shoulders_ = 0;
    shoulder_chord_ = false;
}
void Gamepad::event(const SDL_Event &e) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED ||
        e.type == SDL_EVENT_GAMEPAD_REMAPPED)
        refresh_ = true;
}
void Gamepad::update_device() {
    if (device_ && !SDL_GamepadConnected(device_)) {
        close();
        name_.clear();
        previous_.fill(false);
        refresh_ = true;
    }
    if (!device_ && refresh_) {
        int count = 0;
        auto *ids = SDL_GetGamepads(&count);
        for (int i = 0; i < count && !device_; ++i)
            if (!preferred_ || ids[i] == preferred_)
                device_ = SDL_OpenGamepad(ids[i]);
        SDL_free(ids);
        if (device_) {
            const auto *name = SDL_GetGamepadName(device_);
            name_ = name ? name : "SDL gamepad";
        }
    }
    refresh_ = false;
}
PadFrame Gamepad::sample(bool captured, bool possessed, bool flying) {
    flying = flying && !possessed;
    update_device();
    PadFrame p;
    if (!device_)
        return p;
    p.connected = true;
    auto axis = [&](SDL_GamepadAxis a) {
        return std::clamp(SDL_GetGamepadAxis(device_, a) / 32767.f, -1.f, 1.f);
    };
    auto stick = [&](SDL_GamepadAxis ax, SDL_GamepadAxis ay, float &x, float &y) {
        const float a = axis(ax), b = axis(ay), length = std::hypot(a, b);
        // Radial dead zone retains direction and bounds diagonal speed.
        if (length > .19f) {
            const float magnitude = std::min(1.f, (length - .19f) / .81f);
            x = a / length * magnitude;
            y = b / length * magnitude;
        }
    };
    stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, p.x, p.forward);
    p.forward = -p.forward;
    stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, p.look_x, p.look_y);
    auto button = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(device_, b); };
    auto bind = [&](Action a, bool value, bool enabled = true) {
        const auto i = static_cast<unsigned>(a);
        p.down[i] = !captured && enabled && value;
        p.pressed[i] = p.down[i] && !previous_[i];
        previous_[i] = value;
    };
    const bool south = button(SDL_GAMEPAD_BUTTON_SOUTH);
    const bool right_trigger = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > .25f;
    const bool left_trigger = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > .25f;
    bind(Action::Possess, south, !possessed);
    bind(Action::Jump, south, possessed);
    bind(Action::SelectNext, button(SDL_GAMEPAD_BUTTON_WEST));
    bind(Action::Activate, button(SDL_GAMEPAD_BUTTON_WEST));
    const auto alternate = static_cast<unsigned>(possessed ? Action::SelectNext : Action::Activate);
    p.down[alternate] = p.pressed[alternate] = false;
    bind(Action::Focus, button(SDL_GAMEPAD_BUTTON_NORTH));
    bind(Action::Overview, !possessed && button(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
    bind(Action::FirstPerson, possessed && button(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
    bind(Action::Freecam, !possessed && button(SDL_GAMEPAD_BUTTON_LEFT_STICK));
    bind(Action::Sprint, possessed && button(SDL_GAMEPAD_BUTTON_LEFT_STICK));
    bind(Action::Maps, button(SDL_GAMEPAD_BUTTON_DPAD_UP));
    bind(Action::Pause, button(SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    bind(Action::Mount, button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT), possessed);
    bind(Action::Ability, right_trigger, !flying);
    bind(Action::Secondary, possessed && left_trigger);
    // A jumps while possessed and acquires a body while watching. B and Start
    // open/dismiss menus; ordinary stick/button presses never release a body.
    const auto menu = static_cast<unsigned>(Action::Menu);
    const bool open = button(SDL_GAMEPAD_BUTTON_START) || button(SDL_GAMEPAD_BUTTON_EAST);
    p.pressed[menu] = open && !previous_[menu];
    previous_[menu] = open;
    const auto atlas = static_cast<unsigned>(Action::Atlas);
    const bool back = button(SDL_GAMEPAD_BUTTON_BACK);
    p.pressed[atlas] = back && !previous_[atlas];
    previous_[atlas] = back;
    const bool right_shoulder = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    const bool left_shoulder = button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    const unsigned shoulders = static_cast<unsigned>(right_shoulder) | (static_cast<unsigned>(left_shoulder) << 1);
    if (captured || !possessed) {
        shoulder_chord_ = shoulders != 0;
        constexpr float flight_zoom_rate = 2.5f * std::numbers::ln2_v<float>;
        p.zoom = (static_cast<float>(right_shoulder) - static_cast<float>(left_shoulder)) *
                 (flying ? flight_zoom_rate : 1.f);
    } else if (shoulders == 3) {
        p.pressed[static_cast<unsigned>(Action::ClassAbility3)] = !shoulder_chord_;
        shoulder_chord_ = true;
    } else if (shoulders == 0 && shoulders_ != 0) {
        if (!shoulder_chord_)
            p.pressed[static_cast<unsigned>(shoulders_ == 1 ? Action::ClassAbility1 : Action::ClassAbility2)] = true;
        shoulder_chord_ = false;
    }
    shoulders_ = shoulders;
    p.rise = static_cast<float>(button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
             static_cast<float>(button(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    p.flight_faster = flying && !captured && right_trigger;
    p.flight_slower = flying && !captured && left_trigger;
    if (captured)
        p.x = p.forward = p.look_x = p.look_y = p.zoom = p.rise = 0;
    return p;
}
} // namespace curved
