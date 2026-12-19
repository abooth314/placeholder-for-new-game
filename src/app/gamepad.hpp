#pragma once
#include "app/input.hpp"
#include <string>
namespace curved {
struct PadFrame {
    float x = 0, forward = 0, look_x = 0, look_y = 0, zoom = 0, rise = 0;
    bool connected = false;
    bool flight_faster = false, flight_slower = false;
    std::array<bool, static_cast<unsigned>(Action::Count)> down{}, pressed{};
    bool hit(Action a) const {
        return pressed[static_cast<unsigned>(a)];
    }
    bool aiming() const {
        return connected && (look_x != 0 || look_y != 0 || hit(Action::Ability) || hit(Action::Secondary));
    }
};
inline unsigned class_ability_taps(const Input &input, const PadFrame &pad) {
    unsigned taps = 0;
    for (unsigned slot = 0; slot < class_ability_actions.size(); ++slot)
        if (input.pressed(class_ability_actions[slot]) || pad.hit(class_ability_actions[slot]))
            taps |= 1U << slot;
    return taps;
}
// Device lifetime belongs to the application, never to the simulation or settings.
class Gamepad {
  public:
    ~Gamepad();
    // Zero follows normal hot-plug discovery. A nonzero ID pins this adapter to
    // one device, without falling back to unrelated controllers after unplug.
    explicit Gamepad(SDL_JoystickID preferred = 0) : preferred_(preferred) {}
    Gamepad(const Gamepad &) = delete;
    Gamepad &operator=(const Gamepad &) = delete;
    void event(const SDL_Event &event);
    void close();
    // Open/hot-plug devices even while a menu owns input, without consuming
    // gameplay button edges. SDL only generates gamepad input for open devices.
    void update_device();
    PadFrame sample(bool captured, bool possessed = false, bool flying = false);
    const std::string &name() const {
        return name_;
    }
    SDL_JoystickID id() const {
        return device_ ? SDL_GetGamepadID(device_) : 0;
    }

  private:
    SDL_Gamepad *device_ = nullptr;
    SDL_JoystickID preferred_ = 0;
    bool refresh_ = true;
    std::string name_;
    std::array<bool, static_cast<unsigned>(Action::Count)> previous_{};
    unsigned shoulders_ = 0;
    bool shoulder_chord_ = false;
};
} // namespace curved
