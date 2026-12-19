#pragma once
#include "assets/mesh.hpp"
#include "view/actor_motion.hpp"

namespace curved::combat_art {
// The foreground fade uses the rendered pose clock, including interpolation
// at both ends of a stroke. A raised guard by itself stays fully opaque.
inline double strike_window(const WeaponAction &action, double elapsed) {
    if (action.phase != WeaponPhase::Blade)
        return 0.;
    return pose_ease((elapsed - blade_windup(action) + .072) / .085) *
           (1. - pose_ease((elapsed - blade_follow(action)) / .16));
}

// Two-sided strip for the renderer's depth-tested transparent pass. In the
// shader X faces across the projected segment and Z runs from tail to head.
inline std::vector<Vertex> streak_mesh() {
    const auto corner = [](float x, float z) -> Vertex {
        return {x, 0, z, 0, 1, 0, 1, 1, 1, 1, 0, 0, .99f};
    };
    const auto a = corner(-1, -.5f), b = corner(1, -.5f), c = corner(1, .5f), d = corner(-1, .5f);
    return {a, b, c, a, c, d, c, b, a, d, c, a};
}

// A short exposure of the native stroke in the current actor frame.
// Never predict a future position or continue a slash through a block.
template <typename Emit>
void blade_trail(const h3::Space &h, h3::Vec feet, const WeaponAction &action, double reach, double crouch,
                 int segments, Emit emit) {
    if (action.phase != WeaponPhase::Blade || action.thrust || segments < 1)
        return;
    constexpr double exposure = .064;
    const double now = action.elapsed;
    const double start = std::max(now - exposure, blade_windup(action));
    const double stop = action.contact == BladeContact::None ? blade_follow(action) : action.contact_at;
    const double end = std::min(now, stop);
    if (end - start < .003)
        return;
    const auto point = [&](double t) {
        const auto edge = native_blade(h, feet, action.yaw, action.pitch, t, action, reach, action.left_hand, crouch);
        return h.interpolate(edge.grip, edge.tip, action.overhead ? .89 : .945);
    };
    auto prior = point(start);
    for (int i = 1; i <= segments; ++i) {
        const double t = std::lerp(start, end, double(i) / segments);
        const auto p = point(t);
        const double fade = 1. - (now - t) / exposure;
        emit(prior, p, fade);
        prior = p;
    }
}
} // namespace curved::combat_art
