#pragma once
#include <array>
#include <string>
#include <vector>

namespace curved {
enum class MountFamily { Horse, Stag, Ram, Lynx, Panther, Boar, Drake };
enum class MountColor { Coat, Light, Dark, Mane, Cloth, Metal, Trim, Leather, Eye, Count };
struct MountDef {
    std::string id, name;
    MountFamily family;
    std::array<double, 3> body;
    double body_y, leg_width;
    std::array<double, 2> head;
    double seat_y;
    std::array<std::array<float, 3>, static_cast<unsigned>(MountColor::Count)> palette;
    std::vector<std::string> details;
    double stride, lift, cycle, weight;
    std::string step_sound, voice_sound, tack_sound;

    const auto &color(MountColor channel) const { return palette[static_cast<unsigned>(channel)]; }
    bool equine() const { return family == MountFamily::Horse || family == MountFamily::Stag; }
    bool feline() const { return family == MountFamily::Lynx || family == MountFamily::Panther; }
};
struct RiderKey {
    double time;
    std::array<double, 3> hip, left, right;
    double reach, lean;
};
struct RidingMotion {
    std::vector<RiderKey> mount, dismount;
    double mount_seconds = 2.8, dismount_seconds = 2.45;
    double stance = .62;
    std::array<double, 4> phase{0, .5, .75, .25}; // Front L/R and rear L/R
    double body_bob = .035, body_roll = .035, idle_breath = .018, idle_head = .035, tail_sway = .16;
    double special_seconds = 1.75, rise_until = .34, hold_until = .52;
    double rear_angle = .24, front_lift = .46, head_toss = .16;
};
} // namespace curved
