#include "sim/weapon.hpp"
#include "sim/class_abilities.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
double ease(double n) {
    n = std::clamp(n, 0., 1.);
    return n * n * (3 - 2 * n);
}
LocalBlade interpolate(LocalBlade a, LocalBlade b, double t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t), std::lerp(a.z, b.z, t),
            std::lerp(a.dx, b.dx, t), std::lerp(a.dy, b.dy, t), std::lerp(a.dz, b.dz, t)};
}
LocalBlade blade_pose(const WeaponAction &action, double time, double pitch, double eye_height, LocalBlade rest) {
    const double up = std::sin(pitch), forward = std::cos(pitch);
    const auto stroke = [&](double progress) {
        // Author the stroke in the aim frame. At the crossing, the grip and
        // edge lie on the same sightline for either direction and either hand.
        LocalBlade blade;
        if (action.thrust) {
            // An aimed thrust extends along the sightline throughout the
            // strike. The windup still brings the weapon up from its rest.
            const double tucked = action.aimed ? 0. : std::pow(1. - std::min(progress * 2., 1.), 3);
            blade = {-.40 * tucked, -.28 * tucked, std::lerp(-.14, .84, progress), 0, 0, 1};
        } else if (action.overhead) {
            const double step = 2. * progress - 1.;
            const double elevation = -.98 * step;
            blade = {.25 * step, -.42 * step, .63 - .30 * std::abs(step),
                     0, std::sin(elevation), std::cos(elevation)};
        } else {
            const double step = 2. * progress - 1.;
            const double side = action.reverse ? -step : step;
            const double angle = 1.12 * side, elevation = -.32 * step;
            blade = {.44 * side, -.28 * step, .68 - .26 * step * step,
                     std::sin(angle) * std::cos(elevation), std::sin(elevation),
                     std::cos(angle) * std::cos(elevation)};
        }
        return LocalBlade{blade.x, eye_height + blade.y * forward + blade.z * up, blade.z * forward - blade.y * up,
                          blade.dx, blade.dy * forward + blade.dz * up, blade.dz * forward - blade.dy * up};
    };
    const double windup = blade_windup(action), follow = blade_follow(action);
    const auto active = [&](double at) { return stroke(ease((at - windup) / (follow - windup))); };
    if (time < windup)
        return interpolate(rest, stroke(0), ease(time / windup));
    const double ready = std::max(sword_cycle, action.ready_at);
    if (action.contact != BladeContact::None && time >= action.contact_at) {
        const auto hit = active(action.contact_at);
        const double hold = action.contact_at + .040;
        if (time < hold)
            return hit;
        auto recoil = hit;
        if (action.contact != BladeContact::Body) {
            recoil.z -= .22;
            recoil.dy += .32;
            recoil.dx -= hit.dx * .25;
        }
        const double bounced = hold + .085;
        if (time < bounced)
            return interpolate(hit, recoil, ease((time - hold) / (bounced - hold)));
        return interpolate(recoil, rest, ease((time - bounced) / std::max(.05, ready - bounced)));
    }
    if (time <= follow)
        return active(time);
    return interpolate(stroke(1), rest, ease((time - follow) / (ready - follow)));
}
} // namespace
double sword_length(double reach) {
    return std::clamp(reach - .70, .36, 3.0);
}
NativeBlade native_blade(const h3::Space &h, h3::Vec feet, double yaw, double pitch, double elapsed,
                         const WeaponAction &action, double reach, bool left, double crouch) {
    const bool striking = action.phase == WeaponPhase::Blade && elapsed >= 0 && left == action.left_hand;
    const double eye_height = character_eye_height - (striking ? double(action.sneak_attack) : crouch) * sneak_crouch;
    constexpr LocalBlade crouched{-.43, .76, .27, -.25, .13, .98};
    const auto rest = interpolate(blade_rest, crouched, crouch);
    auto pose = striking ? blade_pose(action, elapsed, pitch, eye_height, rest) : rest;
    if (left) {
        pose.x = -pose.x;
        pose.dx = -pose.dx;
    }
    const auto eye = h.offset(feet, 0, eye_height, 0);
    const auto f = h.frame(eye, h.transport_yaw(feet, eye, yaw));
    const auto grip = h.exp(eye, f.east * pose.x + f.up * (pose.y - eye_height) + f.north * pose.z);
    const auto dir = h.unit(h.transport(eye, grip, f.east * pose.dx + f.up * pose.dy + f.north * pose.dz));
    return {grip, h.exp(grip, dir * sword_length(reach))};
}
NativeShield native_shield(const h3::Space &h, h3::Vec feet, double yaw, double raised) {
    const double lift = ease(raised);
    const auto f = h.frame(feet, yaw + std::lerp(.36, 0., lift));
    const auto p = h.offset(feet, std::lerp(.61, .07, lift), std::lerp(1.10, 1.22, lift),
                            std::lerp(.37, .76, lift), yaw);
    return {p, {h.transport(feet, p, f.east), h.transport(feet, p, f.up), h.transport(feet, p, f.north)}};
}
bool has_staff_action(const WeaponAction &action) {
    return action.phase == WeaponPhase::Charge || action.phase == WeaponPhase::Recover;
}
double staff_pitch(const Actor &actor, const WeaponAction &action) {
    return has_staff_action(action) ? action.pitch : actor.facing_requested ? actor.facing_pitch : 0.;
}
NativeStaff staff_cast_pose(const h3::Space &h, h3::Vec feet, double yaw, double pitch, bool healing) {
    const auto eye = h.offset(feet, 0, 1.65, 0);
    const auto f = h.frame(eye, h.transport_yaw(feet, eye, yaw));
    const double look = std::clamp(pitch, -.69, .69);
    const auto forward = f.north * std::cos(look) + f.up * std::sin(look);
    const auto up = f.up * std::cos(look) - f.north * std::sin(look);
    // The grip stays within the character's reach and far enough from the
    // eye for both the gauntlet and the crystal to fit the first-person lens.
    const auto grip = h.exp(eye, f.east * (healing ? -.34 : -.30) - up * .34 + forward * .73);
    const double angle = healing ? .52 : .66;
    const auto shaft = up * std::cos(angle) + forward * std::sin(angle);
    const auto front = forward * std::cos(angle) - up * std::sin(angle);
    const h3::Frame frame{h.transport(eye, grip, f.east), h.transport(eye, grip, shaft), h.transport(eye, grip, front)};
    const auto tip = h.exp(grip, frame.up * (healing ? staff_crystal_height : focus_crystal_height) +
                                     frame.north * (healing ? 0 : focus_crystal_forward));
    return {grip, tip, frame};
}
std::optional<double> shield_contact(const h3::Space &h, const NativeShield &shield, h3::Vec from,
                                     h3::Vec to, double radius) {
    const auto a = h.log(shield.center, from), b = h.log(shield.center, to), d = b - a;
    if (h.dot(d, shield.frame.north) >= -1e-7)
        return {};
    double enter = 0, leave = 1;
    const std::array axes{shield.frame.east, shield.frame.up, shield.frame.north};
    const std::array upper{shield_half_width + radius, shield.upper + radius, shield_half_depth + radius};
    const std::array lower{shield_half_width + radius, shield.lower + radius, shield_half_depth + radius};
    for (std::size_t i = 0; i < axes.size(); ++i) {
        const double start = h.dot(a, axes[i]), step = h.dot(d, axes[i]);
        if (std::abs(step) < 1e-9) {
            if (start < -lower[i] || start > upper[i])
                return {};
        } else {
            const double first = (-lower[i] - start) / step, last = (upper[i] - start) / step;
            enter = std::max(enter, std::min(first, last));
            leave = std::min(leave, std::max(first, last));
        }
        if (enter > leave)
            return {};
    }
    return enter;
}
} // namespace curved
